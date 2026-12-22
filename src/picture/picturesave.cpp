// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
#include "picture.h"
#include "pictureload_p.h"
#include "stereo-jpeg.h"
#include "stereo-policy.h"
#include "viewsize_p.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QImageReader>
#include <QTemporaryFile>
#include <QtEndian>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace Stereo
{
namespace
{
using Layout = Picture::Layout;
using Order = Picture::EyeOrder;
QString message(const char *text) { return QCoreApplication::translate("Stereo::PictureSave", text); }
struct Segment {
    qsizetype begin, payload, end, prefix;
    unsigned marker;
};
struct Jpeg {
    QList<Segment> segments;
    qsizetype end = 0;
    int width = 0, height = 0;
    bool lossless = false;
};
// ITU-T T.81 (1992), Annex B: length excludes marker, FF00 is stuffed data;
// restart markers are in scans; other markers end a scan. Never search opaque payloads.
bool scan(const QByteArray &data, qsizetype begin, Jpeg &jpeg)
{
    if (begin < 0 || begin > data.size() - 2 || data.mid(begin, 2) != QByteArray::fromHex("ffd8"))
        return false;
    qsizetype pos = begin + 2;
    bool entropy = false, frame = false, scans = false;
    while (pos < data.size()) {
        if (entropy) {
            if (uchar(data[pos++]) != 0xff)
                continue;
            const qsizetype markerStart = pos - 1;
            while (pos < data.size() && uchar(data[pos]) == 0xff)
                ++pos;
            if (pos == data.size())
                return false;
            unsigned marker = uchar(data[pos]);
            if (marker == 0 || (marker >= 0xd0 && marker <= 0xd7)) {
                ++pos;
                continue;
            }
            pos = markerStart;
            entropy = false;
        }
        const qsizetype start = pos;
        if (uchar(data[pos++]) != 0xff)
            return false;
        while (pos < data.size() && uchar(data[pos]) == 0xff)
            ++pos;
        if (pos == data.size())
            return false;
        const qsizetype markerBegin = pos - 1;
        unsigned marker = uchar(data[pos++]);
        if (marker == 0xd9) {
            jpeg.end = pos;
            return frame && scans;
        }
        if (marker == 0 || marker == 0xd8 || (marker >= 0xd0 && marker <= 0xd7))
            return false;
        if (marker == 1)
            continue;
        if (pos > data.size() - 2)
            return false;
        unsigned length = qFromBigEndian<quint16>(data.constData() + pos);
        if (length < 2 || length > unsigned(data.size() - pos))
            return false;
        const qsizetype payload = pos + 2, end = pos + length;
        if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc) {
            if (frame || length < 11)
                return false;
            unsigned components = uchar(data[payload + 5]);
            if (!components || length != 8 + components * 3)
                return false;
            jpeg.height = qFromBigEndian<quint16>(data.constData() + payload + 1);
            jpeg.width = qFromBigEndian<quint16>(data.constData() + payload + 3);
            if (!jpeg.width || !jpeg.height)
                return false;
            jpeg.lossless = marker == 0xc3 || marker == 0xc7 || marker == 0xcb || marker == 0xcf;
            frame = true;
        }
        if (marker == 0xda) {
            if (!frame || length < 8 || length != 6 + 2 * unsigned(uchar(data[payload])))
                return false;
            entropy = true;
            scans = true;
        }
        jpeg.segments.append({ markerBegin, payload, end, start, marker });
        pos = end;
    }
    return false;
}
QList<Segment> segments(const QByteArray &data, const Jpeg &jpeg, unsigned marker, const QByteArray &id)
{
    QList<Segment> result;
    for (auto segment : jpeg.segments)
        if (segment.marker == marker && segment.end - segment.payload >= id.size() && data.mid(segment.payload, id.size()) == id)
            result << segment;
    return result;
}
// An unmarked picture stored turned is shown turned, a marked one as it is stored (row 1318): a mark written into it would
// change the eyes the person saw when they chose it. The reason said where the comparison with those eyes, or the
// descriptor written for them, does not hold for such a file.
bool storedTurned(const QString &path) { return Picture::appliedOrientation(path) != QImageIOHandler::TransformationNone; }
QString storedTurnedReason()
{
    return message(QT_TRANSLATE_NOOP("Stereo::PictureSave",
        "The picture is stored turned or mirrored in the file, and a 3D mark saved into it would change how it is shown. Save the picture upright with a picture editor first, then save the correction."));
}
bool equalPixels(const QImage &a, const QImage &b)
{
    return !a.isNull() && !b.isNull() && a.convertToFormat(QImage::Format_RGBA8888) == b.convertToFormat(QImage::Format_RGBA8888);
}
QString rewrite(const QByteArray &original, int layout, Order order, QByteArray &candidate)
{
    candidate.resize(original.size() + 65537);
    size_t size = 0;
    const int result = stereo_jpeg_correct(
        original.constData(), size_t(original.size()), layout, order == Order::RightFirst, candidate.data(), size_t(candidate.size()), &size);
    if (result == STEREO_JPEG_OK) {
        candidate.resize(qsizetype(size));
        return {};
    }
    candidate.clear();
    switch (result) {
    case STEREO_JPEG_LOSSLESS:
        return message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "Lossless JPEG cannot yet be verified by the picture reader; the file was kept."));
    case STEREO_JPEG_MPO:
        return message(QT_TRANSLATE_NOOP(
            "Stereo::PictureSave", "The MPO is not a valid complete two-view disparity pair with matching base-viewpoint references."));
    case STEREO_JPEG_DESCRIPTOR:
        return message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The JPS descriptor is invalid or ambiguous; correct its fields before saving."));
    case STEREO_JPEG_GEOMETRY:
        return message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The chosen JPS packing and separation do not fit the stored pixel dimensions."));
    case STEREO_JPEG_TRAILING:
        return message(
            QT_TRANSLATE_NOOP("Stereo::PictureSave", "The JPEG has unindexed trailing data; metadata-only save cannot preserve its offsets safely."));
    default:
        return message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The JPEG segments or scan data are truncated or invalid."));
    }
}
QString rewriteJps(const QByteArray &original, const Picture &chosen, QByteArray &candidate)
{
    int layout = 0;
    switch (chosen.layout) {
    case Layout::None:
        break;
    case Layout::SideBySide:
        layout = 2;
        break;
    case Layout::TopAndBottom:
        layout = 3;
        break;
    case Layout::Rows:
        layout = 1;
        break;
    default:
        return message(QT_TRANSLATE_NOOP(
            "Stereo::PictureSave", "JPS cannot describe the chosen packing. Choose side by side, top and bottom, rows, red/cyan or mono."));
    }
    if (chosen.anaglyph != Picture::AnaglyphColorPair::None) {
        if (chosen.anaglyph != Picture::AnaglyphColorPair::RedCyan)
            return message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "JPS can describe only red/cyan anaglyphs."));
        layout = 4;
    }
    return rewrite(original, layout, chosen.eyeOrder, candidate);
}
// PNG (W3C PNG Specification, third edition): the 8-byte signature (5.2), then chunks of a 4-byte length, a 4-byte type,
// the data and a CRC over type and data (5.3, 5.5); IHDR first, IEND last (5.6). Only the chunk headers are read: never
// a chunk's data, except IHDR's width.
const QByteArray pngSignature = QByteArray::fromHex("89504e470d0a1a0a");
struct PngChunk {
    qsizetype begin;
    quint32 length;
    QByteArray type;
};
struct Png {
    QList<PngChunk> chunks;
    qsizetype end = 0; // just after IEND; anything there is kept as it is
    quint32 width = 0;
    bool signature = false; // dSIG
};
bool parsePng(const QByteArray &data, Png &png)
{
    if (!data.startsWith(pngSignature))
        return false;
    qsizetype pos = pngSignature.size();
    bool imageData = false;
    while (data.size() - pos >= 12) {
        const quint32 length = qFromBigEndian<quint32>(data.constData() + pos);
        // 5.3: the length "is restricted to 2^31-1 bytes"
        if (length > 0x7fffffffu || quint64(data.size() - pos - 12) < length)
            return false;
        const QByteArray type = data.mid(pos + 4, 4);
        for (const char c : type)
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')))
                return false;
        if (png.chunks.isEmpty() && (type != "IHDR" || length != 13))
            return false;
        png.chunks.append({pos, length, type});
        imageData = imageData || type == "IDAT";
        png.signature = png.signature || type == "dSIG";
        pos += 12 + qsizetype(length);
        if (type == "IEND") {
            png.end = pos;
            png.width = qFromBigEndian<quint32>(data.constData() + png.chunks.first().begin + 8);
            return imageData && png.width > 0;
        }
    }
    return false;
}
quint32 pngCrc(const QByteArray &typeAndData)
{
    // 5.5: the CRC-32 of ISO 3309 and ITU-T V.42, over the chunk type and data
    quint32 crc = 0xffffffffu;
    for (const char c : typeAndData) {
        crc ^= quint8(c);
        for (int k = 0; k < 8; ++k)
            crc = crc & 1 ? 0xedb88320u ^ (crc >> 1) : crc >> 1;
    }
    return crc ^ 0xffffffffu;
}
// The datastream with one sTER chunk of mode right after IHDR ("If present, the sTER chunk must appear before the first
// IDAT chunk", PNG Extensions 1.4.0, 3.6; "Multiple OK? No", section 2), every other chunk and the bytes after IEND as
// they were. A mode of -1 writes no sTER chunk.
QByteArray pngWithStereo(const QByteArray &data, const Png &png, int mode)
{
    const PngChunk &header = png.chunks.first();
    QByteArray result = data.left(header.begin + 12 + header.length);
    if (mode >= 0) {
        const QByteArray body = QByteArray("sTER") + char(mode);
        char length[4], crc[4];
        qToBigEndian<quint32>(1, length);
        qToBigEndian<quint32>(pngCrc(body), crc);
        result += QByteArray(length, 4) + body + QByteArray(crc, 4);
    }
    for (qsizetype i = 1; i < png.chunks.size(); ++i)
        if (png.chunks[i].type != "sTER")
            result += data.mid(png.chunks[i].begin, 12 + qsizetype(png.chunks[i].length));
    return result + data.mid(png.end);
}
// Preserve filesystem metadata, including ACLs; the legacy swap xattr is consumed by this save.
// Failure to preserve an attribute aborts before replacement rather than discarding it.
bool copyAttributes(int source, int destination)
{
    ssize_t count = flistxattr(source, nullptr, 0);
    if (count < 0)
        return errno == ENOTSUP;
    QByteArray names(count, Qt::Uninitialized);
    if (flistxattr(source, names.data(), size_t(names.size())) != count)
        return false;
    for (qsizetype i = 0; i < names.size();) {
        QByteArray name = QByteArray(names.constData() + i);
        i += name.size() + 1;
        if (name == "user.stereo-policy.swap-eyes")
            continue;
        ssize_t size = fgetxattr(source, name.constData(), nullptr, 0);
        if (size < 0)
            return false;
        QByteArray bytes(size, Qt::Uninitialized);
        if (fgetxattr(source, name.constData(), bytes.data(), size_t(bytes.size())) != size
            || fsetxattr(destination, name.constData(), bytes.constData(), size_t(bytes.size()), 0))
            return false;
    }
    return true;
}
// The one transaction of every format: the candidate is written beside the original, read back byte for byte, shown
// through the ordinary loader and compared with the chosen eyes, given the original's owner, permissions and
// attributes, and renamed over the original only when the original is still the file that was read. On success the
// stored choice is cleared (the file carries it now) and the file's thumbnails are made again.
Picture::SaveResult replaceFile(const QString &path, QFile &original, const struct stat &source, const QByteArray &bytes,
    const QByteArray &candidate, const Picture &chosen, bool png)
{
    QTemporaryFile temporary(QFileInfo(path).absolutePath() + QStringLiteral("/.stereo-save-XXXXXX.") + QFileInfo(path).suffix());
    if (!temporary.open() || temporary.write(candidate) != candidate.size() || !temporary.flush() || !temporary.seek(0)
        || temporary.readAll() != candidate)
        return { false,
            message(QT_TRANSLATE_NOOP(
                "Stereo::PictureSave", "The temporary picture could not be written, read back or replaced; the original was kept.")) };
    const auto actual = Picture::load(temporary.fileName(), {}, OutputMode::Stereo);
    // PNG Extensions 1.4.0, 3.6: sTER marks a stereo pair and nothing else, so PNG cannot say "not 3D"; a picture in the
    // shape of a pair is shown as one without a mark
    if (png && !chosen.isStereo() && actual.isStereo())
        return { false,
            message(QT_TRANSLATE_NOOP("Stereo::PictureSave",
                "PNG has no mark that says a picture is not 3D (PNG Extensions 1.4.0, section 3.6, marks only stereo pairs), and without a mark this picture is shown as a pair by its shape.")) };
    if ((chosen.isStereo()
            && (!actual.isStereo() || chosen.layout != actual.layout || chosen.anaglyph != actual.anaglyph || chosen.eyeOrder != actual.eyeOrder
                || !equalPixels(chosen.left, actual.left) || !equalPixels(chosen.right, actual.right)))
        || (!chosen.isStereo() && (actual.isStereo() || !equalPixels(chosen.original, actual.original)))) {
        if (storedTurned(path))
            return { false, storedTurnedReason() };
        return { false,
            message(QT_TRANSLATE_NOOP(
                "Stereo::PictureSave", "The picture could not be decoded with the chosen layout and eyes; the original was kept.")) };
    }
    if (fchown(temporary.handle(), source.st_uid, source.st_gid) || fchmod(temporary.handle(), source.st_mode & 07777)
        || !copyAttributes(original.handle(), temporary.handle()) || fsync(temporary.handle()))
        return { false,
            message(
                QT_TRANSLATE_NOOP("Stereo::PictureSave", "The temporary picture's ownership, permissions or attributes could not be preserved.")) };
    struct stat current {};
    if (lstat(QFile::encodeName(path).constData(), &current) || current.st_dev != source.st_dev || current.st_ino != source.st_ino
        || current.st_mtim.tv_sec != source.st_mtim.tv_sec || current.st_mtim.tv_nsec != source.st_mtim.tv_nsec
        || current.st_ctim.tv_sec != source.st_ctim.tv_sec || current.st_ctim.tv_nsec != source.st_ctim.tv_nsec || !original.seek(0)
        || original.readAll() != bytes)
        return { false,
            message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The original picture changed during the save; retry with the current file.")) };
    if (::rename(QFile::encodeName(temporary.fileName()).constData(), QFile::encodeName(path).constData()))
        return { false,
            message(QT_TRANSLATE_NOOP(
                "Stereo::PictureSave", "The temporary picture could not be written, read back or replaced; the original was kept.")) };
    temporary.setAutoRemove(false);
    // The file carries the correction now, so the choice kept for it is unmarked again for every program; left in the
    // store it would be applied a second time, over the file's new mark.
    QString kept;
    if (stereo_policy_set_file_choice(QFile::encodeName(path).constData(), nullptr) != 0) {
        // The file is as the person asked for it and is not taken back; what is wrong now, and what ends it, is said
        const QString why = QString::fromLocal8Bit(strerror(errno));
        kept = message(QT_TRANSLATE_NOOP("Stereo::PictureSave",
            "The file carries the correction now, but the correction kept for it could not be removed: %1. Until it is removed, the picture is shown with both, which exchanges swapped eyes once more. When it can be removed, choose \"Automatic\" and turn off \"Swap left and right eyes\" for this file in \"3D Input Format\"."))
                   .arg(why);
    }
    Picture::dropThumbnails(path);
    return { true, kept };
}
// A PNG carries the correction in its sTER chunk (Extensions to the PNG 1.2 Specification, version 1.4.0, section 3.6,
// the register's text since version 1.3.0), the rule sView's picture viewer writes by (StPngStereo::setupSter): mode 1
// for the left eye's picture on the left, mode 0 for the right eye's; a picture shown flat has no sTER chunk. What the
// chunk cannot describe is refused with its reason, the file untouched: nothing is padded, cut or converted.
Picture::SaveResult savePng(const QString &path, QFile &original, const struct stat &source, const QByteArray &bytes, const Picture::Options &requested)
{
    Png png;
    if (!parsePng(bytes, png))
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The PNG chunks are truncated or invalid.")) };
    // PNG Extensions 1.4.0, section 2: dSIG chunks come "In pairs, immediately after IHDR and before IEND" and sign the
    // datastream; any change to the file would break the signature
    if (png.signature)
        return { false,
            message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "This PNG carries a digital signature (dSIG), which any change to the file would break.")) };
    Picture::Options options = requested;
    if (options.view != Picture::View::Mono)
        options.view = Picture::View::Stereo;
    // 3.6: "They are arranged side-by-side": the chunk has no value for another packing or for an anaglyph
    const QString sideBySideOnly = message(QT_TRANSLATE_NOOP("Stereo::PictureSave",
        "The PNG stereo mark (sTER) describes only two pictures side by side, left or right eye first (PNG Extensions 1.4.0, section 3.6); choose side by side to save this correction."));
    if (options.view != Picture::View::Mono
        && ((options.inputLayout != Layout::None && options.inputLayout != Layout::SideBySide) || options.anaglyph != Picture::AnaglyphColorPair::None))
        return { false, sideBySideOnly };
    QString problem;
    const Picture chosen = shownForSave(path, options, &problem);
    if (chosen.original.isNull() && !problem.isEmpty())
        return { false, problem }; // too large for this program, or damaged: the reason load() gives
    if (chosen.original.isNull())
        return { false,
            message(QT_TRANSLATE_NOOP(
                "Stereo::PictureSave", "The picture could not be decoded with the chosen layout and eyes; the original was kept.")) };
    int mode = -1;
    if (chosen.isStereo()) {
        if (chosen.layout != Layout::SideBySide || chosen.anaglyph != Picture::AnaglyphColorPair::None)
            return { false, sideBySideOnly };
        // 3.6, how a decoder splits an image W wide: "padding := 15 - ((W - 1) mod 16); if (padding > 7) then error;
        // subimage_width := (W - padding) / 2", the right subimage starting "on a column that is evenly divisible by
        // eight". The mark describes the pair as it is shown only when that split gives the eyes shown: a pair cut in
        // halves needs a width divisible by 16.
        const quint32 padding = 15 - ((png.width - 1) % 16);
        if (padding > 7 || png.width <= padding || quint32(chosen.left.width()) != (png.width - padding) / 2)
            return { false,
                message(QT_TRANSLATE_NOOP("Stereo::PictureSave",
                            "The PNG stereo mark (sTER) starts the right picture on a column divisible by eight (PNG Extensions 1.4.0, section 3.6); in this picture, %1 pixels wide, that would cut the two pictures elsewhere than where they are shown."))
                    .arg(png.width) };
        // 3.6: "When mode==0, the right-eye image appears at the left ... When mode==1, the left-eye image appears at the left"
        mode = chosen.eyeOrder == Order::LeftFirst ? 1 : 0;
    } else if (options.swapEyes && options.view != Picture::View::Mono) {
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The requested layout, eye order or view is invalid.")) };
    }
    const QByteArray candidate = pngWithStereo(bytes, png, mode);
    Png written;
    if (!parsePng(candidate, written))
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The PNG chunks are truncated or invalid.")) };
    return replaceFile(path, original, source, bytes, candidate, chosen, true);
}
}
Picture::SaveResult Picture::saveCorrection(const QString &path, const Options &asked)
{
    // The file is saved as load(path, asked) shows it: the caller's options with the choice the person keeps for this
    // file in the shared store, combined as load() combines them (the caller's own packing first, a stored one where
    // the caller has none, the swaps added up; fileChoice() counts the legacy attribute in its swap).
    Options requested = asked;
    {
        const Options stored = fileChoice(path);
        const bool own = asked.inputLayout != Layout::None || asked.anaglyph != AnaglyphColorPair::None;
        if (!own && (stored.inputLayout != Layout::None || stored.anaglyph != AnaglyphColorPair::None)) {
            requested.inputLayout = stored.inputLayout;
            requested.inputOrder = stored.inputOrder;
            requested.anaglyph = stored.anaglyph;
        }
        if (!own && asked.view == View::Stereo)
            requested.view = stored.view;
        requested.swapEyes = asked.swapEyes != stored.swapEyes;
    }
    QFile original(path);
    if (!original.open(QIODevice::ReadOnly))
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The original picture could not be read completely.")) };
    struct stat source {};
    if (fstat(original.handle(), &source) || !S_ISREG(source.st_mode) || QFileInfo(path).isSymLink())
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "This is a link to the picture, not the picture itself. Save the correction from the picture the link leads to.")) };
    // The save replaces the file by a new one of its name, which its folder allows also for a file the person made read-only:
    // that file is refused as writing into it would be (row 1316). A read-only disk or folder answers when the new file is made.
    if (faccessat(AT_FDCWD, QFile::encodeName(path).constData(), W_OK, AT_EACCESS) && (errno == EACCES || errno == EPERM))
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The file is read-only. Allow writing to it in its properties, then save again.")) };
    const QByteArray bytes = original.readAll();
    if (original.error() != QFileDevice::NoError)
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The original picture could not be read completely.")) };
    if (requested.inputOrder != Order::LeftFirst && requested.inputOrder != Order::RightFirst)
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The requested layout, eye order or view is invalid.")) };
    if (requested.view != View::Stereo && requested.view != View::LeftOnly && requested.view != View::RightOnly && requested.view != View::Mono)
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The requested layout, eye order or view is invalid.")) };
    // A packing chosen for a picture without a mark shows its views at half size by the guess or the person's word (row
    // 747). The marks this save writes cannot say so: PNG's sTER holds only the eye order (PNG Extensions 1.4.0, 3.6), and
    // the JPS descriptor written into a file that had none sets no half size flag; saved, each view would be shown squeezed.
    if (viewSizeFor(path, requested) == ViewSize::Half)
        return { false,
            message(QT_TRANSLATE_NOOP("Stereo::PictureSave",
                "This picture's views are half size, and the 3D mark this save writes cannot say so: saved into the file, each view would be shown squeezed. The correction stays kept for this file.")) };
    if (bytes.startsWith(pngSignature))
        return savePng(path, original, source, bytes, requested);
    Jpeg jpeg;
    if (!scan(bytes, 0, jpeg))
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The JPEG segments or scan data are truncated or invalid.")) };
    if (jpeg.lossless)
        return { false,
            message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "Lossless JPEG cannot yet be verified by the picture reader; the file was kept.")) };
    const bool multi = !segments(bytes, jpeg, 0xe2, QByteArray("MPF\0", 4)).isEmpty();
    if (multi
        && (requested.view == View::Mono || requested.anaglyph != AnaglyphColorPair::None
            || (requested.inputLayout != Layout::None && requested.inputLayout != Layout::MultiView)))
        return { false,
            message(QT_TRANSLATE_NOOP(
                "Stereo::PictureSave", "MPO stores separate disparity views; it cannot describe the chosen packing or a monoscopic correction.")) };
    if (!multi && requested.view != View::Mono && requested.inputLayout != Layout::None && requested.inputLayout != Layout::SideBySide
        && requested.inputLayout != Layout::TopAndBottom && requested.inputLayout != Layout::Rows)
        return { false,
            message(QT_TRANSLATE_NOOP(
                "Stereo::PictureSave", "JPS cannot describe the chosen packing. Choose side by side, top and bottom, rows, red/cyan or mono.")) };
    if (!multi && requested.view != View::Mono && requested.anaglyph != AnaglyphColorPair::None && requested.anaglyph != AnaglyphColorPair::RedCyan)
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "JPS can describe only red/cyan anaglyphs.")) };
    Options options = requested;
    if (options.view != View::Mono)
        options.view = View::Stereo;
    QString problem;
    const Picture chosen = shownForSave(path, options, &problem);
    if (chosen.original.isNull() && !problem.isEmpty())
        return { false, problem }; // too large for this program, or damaged: the reason load() gives
    if (chosen.original.isNull())
        return { false,
            message(QT_TRANSLATE_NOOP(
                "Stereo::PictureSave", "The picture could not be decoded with the chosen layout and eyes; the original was kept.")) };
    if (!chosen.isStereo() && options.swapEyes && options.view != View::Mono)
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The requested layout, eye order or view is invalid.")) };
    QByteArray candidate;
    QString error;
    if (multi) {
        if (chosen.layout != Layout::MultiView || chosen.anaglyph != AnaglyphColorPair::None)
            return { false,
                message(QT_TRANSLATE_NOOP("Stereo::PictureSave",
                    "MPO stores separate disparity views; it cannot describe the chosen packing or a monoscopic correction.")) };
        error = rewrite(bytes, 5, chosen.eyeOrder, candidate);
    } else
        error = rewriteJps(bytes, chosen, candidate);
    if (!error.isEmpty())
        return { false, storedTurned(path) ? storedTurnedReason() : error };
    Jpeg verified;
    if (!scan(candidate, 0, verified))
        return { false, message(QT_TRANSLATE_NOOP("Stereo::PictureSave", "The JPEG segments or scan data are truncated or invalid.")) };
    return replaceFile(path, original, source, bytes, candidate, chosen, false);
}
}
