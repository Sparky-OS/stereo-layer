// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

#include "picture.h"
#include "heifsize_p.h"
#include "jxlmark_p.h"
#include "mark_p.h"
#include "panorama_p.h"
#include "pictureload_p.h"
#include "stereo-dibr.h"
#include "viewsize_p.h"
#include "stereo-policy.h"
#include "twopictures_p.h"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QColorSpace>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLoggingCategory>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtEndian>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <optional>
#include <vector>
#include <zlib.h>

namespace Stereo
{
Q_LOGGING_CATEGORY(qLcPicture, "org.sparky.stereo.picture")
namespace
{
bool hasJpsDescriptor(const QByteArray &data)
{
    if (!data.startsWith(QByteArray::fromHex("ffd8"))) {
        return false;
    }
    qsizetype offset = 2;
    while (offset + 4 <= data.size() && uchar(data[offset]) == 0xff) {
        const uchar marker = uchar(data[offset + 1]);
        if (marker == 0xff) {
            ++offset;
            continue;
        }
        if (marker == 0xda || marker == 0xd9) {
            break;
        }
        const auto length = qFromBigEndian<quint16>(data.constData() + offset + 2);
        if (length < 2 || offset + 2 + length > data.size()) {
            break;
        }
        if (marker == 0xe3 && length >= 16 && data.mid(offset + 4, 8) == "_JPSJPS_") {
            return true;
        }
        offset += 2 + length;
    }
    return false;
}

bool hasStereoMpfIndex(const QByteArray &data)
{
    if (!data.startsWith(QByteArray::fromHex("ffd8")))
        return false;
    qsizetype offset = 2;
    while (offset + 4 <= data.size() && uchar(data[offset]) == 0xff) {
        const uchar marker = uchar(data[offset + 1]);
        if (marker == 0xda || marker == 0xd9)
            break;
        const auto length = qFromBigEndian<quint16>(data.constData() + offset + 2);
        if (length < 2 || offset + 2 + length > data.size())
            break;
        if (marker == 0xe2 && length >= 14 && data.mid(offset + 4, 4) == QByteArrayLiteral("MPF\0")) {
            const QByteArrayView tiff(data.constData() + offset + 8, length - 6);
            if (tiff.size() < 8 || (tiff.first(2) != "II" && tiff.first(2) != "MM"))
                return false;
            const bool little = tiff.startsWith("II");
            const auto read16
                = [&](qsizetype at) { return little ? qFromLittleEndian<quint16>(tiff.data() + at) : qFromBigEndian<quint16>(tiff.data() + at); };
            const auto read32
                = [&](qsizetype at) { return little ? qFromLittleEndian<quint32>(tiff.data() + at) : qFromBigEndian<quint32>(tiff.data() + at); };
            const qint64 ifd = read32(4);
            if (read16(2) != 42 || ifd < 8 || ifd + 2 > tiff.size())
                return false;
            const int fields = read16(ifd);
            if (ifd + 2 + qint64(fields) * 12 + 4 > tiff.size())
                return false;
            bool twoImages = false;
            qint64 entries = -1;
            for (qsizetype at = ifd + 2; at < ifd + 2 + fields * 12; at += 12) {
                if (read16(at) == 0xb001 && read16(at + 2) == 4 && read32(at + 4) == 1)
                    twoImages = read32(at + 8) == 2;
                if (read16(at) == 0xb002 && read16(at + 2) == 7 && read32(at + 4) == 32)
                    entries = read32(at + 8);
            }
            const qint64 attributeIfd = read32(ifd + 2 + fields * 12);
            if (attributeIfd != 0) {
                if (attributeIfd < 8 || attributeIfd + 2 > tiff.size())
                    return false;
                const int attributes = read16(attributeIfd);
                if (attributeIfd + 2 + qint64(attributes) * 12 + 4 > tiff.size())
                    return false;
                for (qsizetype at = attributeIfd + 2; at < attributeIfd + 2 + attributes * 12; at += 12) {
                    if (read16(at) == 0xb101 && read16(at + 2) == 4 && read32(at + 4) == 1 && read32(at + 8) == 0)
                        return false;
                }
            }
            return twoImages && entries >= 8 && entries + 32 <= tiff.size() && (read32(entries) & 0x07ffffff) == 0x020002
                && (read32(entries + 16) & 0x07ffffff) == 0x020002;
        }
        offset += 2 + length;
    }
    return false;
}

// The JXLStereo mark of a JPEG XL file, read from all of it (a box may come after the codestream), for the picture as
// presented: the reader's orientation applied (ISO/IEC 18181-1:2024 D.3.2).
QString jxlFileLayout(const QString &path, const QSize &presented)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QString reason;
    const QString word = jxlStereoLayout(readJxlMark(file), presented, &reason);
    if (!reason.isEmpty()) {
        qCDebug(qLcPicture).noquote() << path << "is shown as authored:" << reason;
    }
    return word;
}

// Where a JPEG's first scan (SOS) or a PNG's first IDAT chunk starts, walked by the lengths the segments and chunks carry
// (ITU-T T.81 B.1.1.4: a marker segment's length follows its marker; PNG third edition 5.3: every chunk starts with its
// length): every mark a JPEG keeps in its marker segments (JPS's APP3, MPO's APP2, XMP in APP1) and a PNG keeps before
// its picture data (sTER, PNG Extensions 1.4.0 3.6) lies before that offset, wherever the writer put it among the other
// segments and chunks (PNG third edition 14.3.2: a decoder assumes nothing of an ancillary chunk's place beyond its
// ordering rule). The device's position is kept. -1 for another format.
qint64 pictureDataOffset(QIODevice &file)
{
    const qint64 kept = file.pos();
    const qint64 size = file.size();
    const auto at = [&file](qint64 offset, int count) {
        return file.seek(offset) ? file.read(count) : QByteArray();
    };
    qint64 offset = -1;
    const QByteArray start = at(0, 8);
    if (start.startsWith(QByteArray::fromHex("ffd8"))) {
        offset = 2;
        while (offset + 4 <= size) {
            const QByteArray marker = at(offset, 4);
            if (marker.size() < 2 || uchar(marker[0]) != 0xff) {
                break;
            }
            const uchar code = uchar(marker[1]);
            if (code == 0xff) {
                // a fill byte before a marker (T.81 B.1.1.2)
                ++offset;
                continue;
            }
            if (code == 0xda || code == 0xd9) {
                break;
            }
            if (code == 0x01 || (code >= 0xd0 && code <= 0xd7)) {
                // TEM and RSTn stand alone, with no length
                offset += 2;
                continue;
            }
            if (marker.size() < 4) {
                break;
            }
            const auto length = qFromBigEndian<quint16>(marker.constData() + 2);
            if (length < 2) {
                break;
            }
            offset += 2 + length;
        }
    } else if (start == QByteArray("\x89PNG\r\n\x1a\n", 8)) {
        offset = 8;
        while (offset + 8 <= size) {
            const QByteArray chunk = at(offset, 8);
            if (chunk.size() < 8) {
                break;
            }
            const QByteArray type = chunk.mid(4, 4);
            if (type == "IDAT" || type == "IEND") {
                break;
            }
            offset += 12 + qint64(qFromBigEndian<quint32>(chunk.constData()));
        }
    }
    file.seek(kept);
    return offset < 0 ? -1 : std::min(offset, size);
}

// The bytes a file's marks are read from (hasJpsDescriptor(), hasStereoMpfIndex(), pngStereoChunk(), the panorama's XMP,
// an SVG's root): a JPEG's marker segments up to its first scan, all of them however long (every JPEG mark is a marker
// segment: JPS's APP3, MPO's APP2, XMP's APP1); a PNG's chunks up to its picture data, all of them, and its first MiB
// (a text chunk may follow the picture data); another format's first MiB. Row 1316: a mark is never looked for in a fixed
// number of bytes. The device's position is kept.
QByteArray markHeader(QFile &file)
{
    const qint64 kept = file.pos();
    const qint64 end = pictureDataOffset(file);
    const bool jpeg = end >= 0 && file.seek(0) && file.peek(2) == QByteArray::fromHex("ffd8");
    QByteArray header = file.seek(0) ? file.read(jpeg ? end : std::max<qint64>(end, 1024 * 1024)) : QByteArray();
    file.seek(kept);
    return header;
}

// A caller's header (a viewer's first MiB of the file it decoded) completed from the file at path, where it ends before
// the file's picture data and is the file's own start.
QByteArray completedHeader(const QByteArray &header, const QString &path)
{
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return header;
    }
    const QByteArray own = markHeader(file);
    return own.size() > header.size() && own.startsWith(header.left(4096)) ? own : header;
}

QSize presentedSize(const QImageReader &reader)
{
    QSize size = reader.size();
    if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)) {
        size.transpose();
    }
    return size;
}

struct Decision {
    Picture::Layout packing = Picture::Layout::None;
    Picture::EyeOrder order = Picture::EyeOrder::LeftFirst;
    Picture::Source source = Picture::Source::None;
    Picture::AnaglyphColorPair anaglyph = Picture::AnaglyphColorPair::None;
    // Only the pixels can tell: anaglyph detection first, then the shape unless a panorama mark vetoes it.
    bool pixels = false;
    // The halves are asked (row 1311) only of a file nothing speaks for: never of a file the person keeps one eye of (chosen
    // by someone who sees a pair), nor of a .pns, which its name says is a pair. Those are decided by the colours and the
    // shape alone, as before the halves were asked. A kept swap of the eyes is no word about it (row 1316).
    bool halves = false;
    bool panorama = false;
    // The file says nothing of itself: no mark, no format that is one (JPS, MPO, the .pns name), no second picture. A
    // packing the person gives such a file has no size (row 747).
    bool unmarked = false;
};

// What the file's marks, its format and the user's choice say, before any pixel is read. kept: the person keeps one eye of
// this file shown.
Decision decide(const QString &fileMetadata, const QByteArray &format, const QByteArray &header, bool second, const Picture::Options &options,
    bool overMark = false, bool kept = false)
{
    Decision result;
    const bool drawing = format == "svg" || format == "svgz";
    QString metadata = fileMetadata;
    if (metadata.isEmpty() && format == "svg")
        metadata = svgStereoLayout(header);
    else if (metadata.isEmpty() && format == "svgz")
        metadata = svgStereoLayout(gunzipHeader(header, 1024 * 1024));
    result.unmarked = metadata.isEmpty() && format != "jps" && format != "mpo" && format != "pns" && !second;
    // The person's packing for this one file (Picture::setFileChoice()) corrects it, whatever the file declares.
    if (overMark && (options.inputLayout != Picture::Layout::None || options.anaglyph != Picture::AnaglyphColorPair::None)) {
        result.packing = options.inputLayout;
        result.order = options.inputOrder;
        result.anaglyph = options.anaglyph;
        result.source = Picture::Source::User;
        return result;
    }
    result.order = metadata.endsWith(QLatin1String("RightFirst")) || metadata == QLatin1String("anaglyphRedRight") ? Picture::EyeOrder::RightFirst
                                                                                                                   : Picture::EyeOrder::LeftFirst;
    const bool fallback = format == "jps" && (metadata.isEmpty() || (metadata == QLatin1String("sideBySideRightFirst") && !hasJpsDescriptor(header)));
    if (format == "mpo" && metadata.isEmpty() && !hasStereoMpfIndex(header)) {
        result.source = Picture::Source::FileMark;
        return result;
    }
    if (!metadata.isEmpty() && !fallback) {
        result.source = Picture::Source::FileMark;
        const Mark mark = readMark(metadata);
        // A still is one moment: views that alternate in time or in a stream's blocks are not in it.
        if (mark.layout != Picture::Layout::FrameSequential && mark.layout != Picture::Layout::BlockLaced) {
            result.packing = mark.layout;
            result.order = mark.order;
            result.anaglyph = mark.anaglyph;
        }
        return result;
    }
    if (options.inputLayout != Picture::Layout::None || options.anaglyph != Picture::AnaglyphColorPair::None) {
        result.packing = options.inputLayout;
        result.order = options.inputOrder;
        result.anaglyph = options.anaglyph;
        result.source = Picture::Source::User;
    } else if (second) {
        result.packing = Picture::Layout::MultiView;
        result.order = Picture::EyeOrder::LeftFirst;
        result.source = Picture::Source::Format;
    } else if (fallback) {
        result.packing = Picture::Layout::SideBySide;
        result.order = Picture::EyeOrder::RightFirst;
        result.source = Picture::Source::Format;
    } else if (!drawing) {
        // A drawing is one picture unless it says otherwise: neither its colours nor its shape make it a pair.
        // The order of a still: the user's choice, the file's marks, then (a call point of its own, the file-name tag
        // reader of libstereo-policy goes here), then the pixels: a shape that may be a pair, and halves that are
        // views of one scene (fromImages()).
        result.pixels = true;
        result.halves = !kept && format != "pns";
        result.panorama = hasEquirectangularPanoramaMark(header);
    }
    return result;
}

// A stereo photograph is two pictures next to each other: from two squares (2:1) to two 16:9 pictures (32:9, 3.56:1),
// with a little margin. A wider picture is a panorama, and a tall one a portrait or a phone screenshot: the shape never
// says top and bottom. Inside that band, a picture without a mark is a side-by-side pair: the last safety net for files that
// say nothing (Daniel, 2026-10-13). One question of the pixels follows it (row 1311): are the halves certainly two
// different pictures (twoPictures())? Only then is the picture flat; halves that match, and halves with too little to
// compare, stay a pair, because a pair with a shallow or no depth has halves a comparison cannot tell from two unrelated
// ones (ORDER 504: asked the other way round, "is it positively a pair?", it left real pairs flat). Picture::pairByContent()
// stays for a program that wants that older comparison itself.
bool pairByShape(const QSize &size) { return stereo_policy_picture_pair_by_shape(size.width(), size.height()) == 1; }

// Why an unmarked picture is shown as a pair or flat, for whoever asks the log (QT_LOGGING_RULES="org.sparky.stereo.picture=true").
void logShape(const QSize &size, bool pair, bool panorama)
{
    if (!qLcPicture().isDebugEnabled() || size.height() <= 0) {
        return;
    }
    const double ratio = double(size.width()) / size.height();
    if (panorama) {
        qCDebug(qLcPicture).noquote() << "unmarked picture" << size << "is shown flat: its XMP says an equirectangular panorama (Photo Sphere)";
    } else if (pair) {
        qCDebug(qLcPicture).noquote() << "unmarked picture" << size << "is a side by side pair by its shape:" << ratio
                                      << ": 1 is between 2:1 and 3.6:1";
    } else {
        qCDebug(qLcPicture).noquote() << "unmarked picture" << size << "is shown flat: no mark, and its shape" << ratio
                                      << ": 1 is outside 2:1 to 3.6:1";
    }
}

// One line for each decision the pixels make about an unmarked picture: the shape, the halves' verdict with its figure and
// counts, and the colours where they decided, so a wrong verdict a person meets comes back with its number.
void logPixels(const QSize &size, bool panorama, bool shape, const TwoPictures &halves, Picture::AnaglyphColorPair anaglyph, const QString &note = QString())
{
    if (!qLcPicture().isDebugEnabled() || size.height() <= 0) {
        return;
    }
    if (!shape && anaglyph == Picture::AnaglyphColorPair::None) {
        logShape(size, false, panorama);
        return;
    }
    const QString ratio = QString::number(double(size.width()) / size.height(), 'f', 3) + QStringLiteral(":1");
    const QString tail = note.isEmpty() ? QString() : QStringLiteral(" ") + note;
    const QString colours = anaglyph == Picture::AnaglyphColorPair::RedCyan    ? QStringLiteral("red and cyan")
        : anaglyph == Picture::AnaglyphColorPair::GreenMagenta                 ? QStringLiteral("green and magenta")
                                                                               : QStringLiteral("amber and blue");
    if (!shape) {
        qCDebug(qLcPicture).noquote() << "unmarked picture" << size << ratio << "is an anaglyph by its colours," << colours
                                      << "(its shape is outside 2:1 to 3.6:1)";
    } else if (anaglyph != Picture::AnaglyphColorPair::None) {
        qCDebug(qLcPicture).noquote() << "unmarked picture" << size << ratio << "is an anaglyph by its colours," << colours
                                      << "(the halves:" << halves.words() + QStringLiteral(";") << halves.counts() + QStringLiteral(")") + tail;
    } else {
        qCDebug(qLcPicture).noquote() << "unmarked picture" << size << ratio << halves.words() + QStringLiteral(";") << halves.counts() + tail;
    }
}

// The decision of an unmarked picture whose halves are not asked (Decision::halves), or could not be compared because the
// whole picture could not be decoded (why): the colours and the shape alone, said with the reason.
void logNotAsked(const QSize &size, bool panorama, bool shape, Picture::AnaglyphColorPair anaglyph, const QString &why)
{
    if (!qLcPicture().isDebugEnabled() || size.height() <= 0) {
        return;
    }
    if (anaglyph != Picture::AnaglyphColorPair::None || !shape) {
        logPixels(size, panorama, false, TwoPictures(), anaglyph);
        return;
    }
    const QString ratio = QString::number(double(size.width()) / size.height(), 'f', 3) + QStringLiteral(":1");
    qCDebug(qLcPicture).noquote() << "unmarked picture" << size << ratio << why;
}

// The width at which the halves of a picture are compared (Picture::pairByContent()).
constexpr int pairSampleWidth = 384;

Picture unpackWithDepth(const QImage &image, Picture::Layout layout, Picture::EyeOrder order, const Picture::DepthOptions &depthOptions);

// What the loader knows of the file besides its pixels (row 747): the size of the views the person keeps for it
// (stereo_policy_file_views()), and the frame's own size where the picture was decoded smaller (a thumbnail).
struct FileFacts {
    int views = STEREO_POLICY_VIEWS_GUESSED;
    QSize frame;
    // the person keeps one eye of the file shown: someone who chose it saw a pair. A kept swap of the eyes says nothing of
    // what the file is (row 1316): its packing is decided as with no choice, and then the eyes are swapped
    bool kept = false;
    // why the whole picture could not be decoded (Qt's allocation limit, a damaged file), empty when it could; the picture
    // at hand is then a second, scaled decode (secondReadSize()) and frame is the file's own size
    QString notWhole;
};

// The size of the second read of an unmarked picture that could not be decoded whole (row 1316): a decode the format's
// handler scales (QImageIOHandler::ScaledSize, JPEG's), as wide as fit asks and at least as wide as the halves' sample
// (STEREO_POLICY_TWO_PICTURES_VIEW pixels per half), never wider than the picture, its height in proportion. Its halves
// are compared as a whole decode's are, from that sample.
QSize secondReadSize(const QSize &size, const QSize &fit)
{
    const int fitted = fit.isEmpty() ? 0 : size.scaled(fit, Qt::KeepAspectRatio).width();
    const int width = std::max(2, std::min(size.width(), std::max(fitted, 2 * STEREO_POLICY_TWO_PICTURES_VIEW)) & ~1);
    return QSize(width, std::max(1, qRound(double(size.height()) * width / size.width())));
}

// A PNG's sTER chunk (PNG Extensions 1.4.0, 3.6: "If present, the sTER chunk must appear before the first IDAT chunk"),
// found in the bytes at hand by walking the chunks: one byte, mode 0 (cross-fuse) or 1 (diverging-fuse), its CRC right
// (PNG third edition 5.3). A chunk with another length or mode, or a wrong CRC, is no mark, as the edition's Qt reader
// takes it (PNG third edition 13.2: "An unexpected value in an ancillary chunk can be handled by ignoring the whole chunk
// as though it were an unknown chunk type"; measured: Qt gives no Stereo3DLayout text for mode 7, an empty chunk or a
// wrong CRC), so this walk and load() never disagree about a file. The edition's Qt reader gives a valid one as the text
// Stereo3DLayout wherever it stands before IDAT, so with it this walk decides nothing (row 1316).
bool pngStereoChunk(const QByteArray &header)
{
    if (!header.startsWith(QByteArray("\x89PNG\r\n\x1a\n", 8))) {
        return false;
    }
    for (qint64 at = 8; at + 8 <= header.size();) {
        const QByteArray type = header.mid(at + 4, 4);
        if (type == "sTER") {
            const quint32 length = qFromBigEndian<quint32>(header.constData() + at);
            if (length != 1 || at + 13 > header.size() || (header.at(at + 8) != 0 && header.at(at + 8) != 1)) {
                return false;
            }
            const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(header.constData() + at + 4), 5));
            return crc == qFromBigEndian<quint32>(header.constData() + at + 9);
        }
        if (type == "IDAT" || type == "IEND") {
            return false;
        }
        at += 12 + qint64(qFromBigEndian<quint32>(header.constData() + at));
    }
    return false;
}

// The picture as a viewer shows it: a decode kept as stored turned by its orientation (QImageIOHandler::Transformation:
// a mirror or a flip first, then a quarter turn clockwise; Rotate180 is both mirrors, Rotate270 both and the turn).
QImage turnedAsShown(const QImage &stored, QImageIOHandler::Transformations turn)
{
    QImage shown = stored;
    if (turn.testFlag(QImageIOHandler::TransformationMirror)) {
        shown = shown.flipped(Qt::Horizontal);
    }
    if (turn.testFlag(QImageIOHandler::TransformationFlip)) {
        shown = shown.flipped(Qt::Vertical);
    }
    if (turn.testFlag(QImageIOHandler::TransformationRotate90)) {
        shown = shown.transformed(QTransform().rotate(90));
    }
    return shown;
}

Picture fromImagesComparing(const QImage &image, const QImage &second, const QString &metadata, const QByteArray &format, const QByteArray &header,
    const Picture::Options &options, OutputMode output, const Picture::DepthOptions &depthOptions = {}, const QImage &depthPicture = {},
    bool overMark = false, const FileFacts &facts = {});

// A HEIF stem group may keep a separate monoscopic primary at image zero.
// The reader names the actual stereo view image numbers without changing that primary.
std::optional<QPair<int, int>> stereoViewIndices(QImageReader &reader)
{
    const QStringList fields = reader.text(QStringLiteral("Stereo3DViewIndices")).split(QLatin1Char(','));
    if (fields.size() != 2) {
        return std::nullopt;
    }
    bool firstOk = false, secondOk = false;
    const int first = fields[0].toInt(&firstOk), second = fields[1].toInt(&secondOk);
    if (!firstOk || !secondOk || first < 0 || second < 0 || first == second || first >= reader.imageCount() || second >= reader.imageCount()) {
        return std::nullopt;
    }
    return QPair(first, second);
}

// Whether a reader's second image is a view of the pair (Multi-Picture Format, multiView marks) or the depth map
// (depthSeparate), so that load() and loadPair() read it.
bool hasSecondImage(int imageCount, const QByteArray &format, const QString &metadata)
{
    return imageCount >= 2 && (format == "mpo" || metadata.startsWith(QLatin1String("multiView")) || metadata == QLatin1String("depthSeparate"));
}

Picture unpackPng(const QImage &image, Picture::EyeOrder order)
{
    const int padding = 15 - ((image.width() - 1) % 16);
    if (padding > 7 || image.width() <= padding) {
        return {};
    }
    const int width = (image.width() - padding) / 2;
    Picture result;
    result.left = image.copy(0, 0, width, image.height());
    result.right = image.copy(width + padding, 0, width, image.height());
    result.layout = Picture::Layout::SideBySide;
    return order == Picture::EyeOrder::RightFirst ? result.swapped() : result;
}
}

bool Picture::pairByContent(const QImage &image)
{
    if (image.isNull())
        return false;
    // The function reduces a larger picture itself; a copy of a few hundred pixels keeps a thumbnailer fast.
    const QImage small = (image.width() > pairSampleWidth ? image.scaledToWidth(pairSampleWidth, Qt::SmoothTransformation) : image)
                             .convertToFormat(QImage::Format_RGB888);
    return stereo_policy_picture_pair_by_content(small.constBits(), small.width(), small.height(), small.bytesPerLine()) == 1;
}

bool Picture::userSwapEyes(const QString &path) { return stereo_policy_file_swap_eyes(QFile::encodeName(path).constData()) == 1; }

bool Picture::setUserSwapEyes(const QString &path, bool swap)
{
    return stereo_policy_set_file_swap_eyes(QFile::encodeName(path).constData(), swap) == 0;
}

bool Picture::canStoreUserSwapEyes(const QString &path) { return stereo_policy_file_swap_eyes(QFile::encodeName(path).constData()) >= 0; }

namespace
{
Picture::Options storedChoice(const QString &path, bool *found = nullptr)
{
    struct stereo_policy_file_choice stored;
    const bool has = stereo_policy_file_choice(QFile::encodeName(path).constData(), &stored) == 1;
    if (found) {
        *found = has;
    }
    Picture::Options choice;
    if (has) {
        choice.inputLayout = Picture::Layout(stored.layout);
        choice.inputOrder = stored.order == STEREO_POLICY_RIGHT_FIRST ? Picture::EyeOrder::RightFirst : Picture::EyeOrder::LeftFirst;
        choice.anaglyph = Picture::AnaglyphColorPair(stored.anaglyph);
        choice.view = Picture::View(stored.view);
        choice.swapEyes = stored.swap_eyes == 1;
    }
    return choice;
}

// The caller's options with the file's stored choice: the caller's own fields win, the swaps add up. facts, when given,
// gets the size of the views kept beside the choice.
Picture::Options withFileChoice(const QString &path, const Picture::Options &caller, bool *overMark, FileFacts *facts = nullptr)
{
    if (facts) {
        stereo_policy_file_views(QFile::encodeName(path).constData(), &facts->views);
    }
    Picture::Options options = caller;
    const Picture::Options stored = storedChoice(path);
    const bool swapKept = Picture::userSwapEyes(path);
    options.swapEyes = (caller.swapEyes != stored.swapEyes) != swapKept;
    if (facts) {
        facts->kept = stored.view == Picture::View::LeftOnly || stored.view == Picture::View::RightOnly;
    }
    if (caller.inputLayout == Picture::Layout::None && caller.anaglyph == Picture::AnaglyphColorPair::None
        && (stored.inputLayout != Picture::Layout::None || stored.anaglyph != Picture::AnaglyphColorPair::None)) {
        options.inputLayout = stored.inputLayout;
        options.inputOrder = stored.inputOrder;
        options.anaglyph = stored.anaglyph;
        *overMark = true;
    }
    // a packing the caller chose itself (a viewer's menu, for this session) is shown: a stored "Not 3D" does not veto it
    if (caller.view == Picture::View::Stereo && caller.inputLayout == Picture::Layout::None && caller.anaglyph == Picture::AnaglyphColorPair::None) {
        options.view = stored.view;
    }
    return options;
}
}

namespace
{
// Why the store did not take what a person chose for a file: the sentence says what stands in the way, the log where
QString notKept(const QByteArray &name, int code)
{
    char entry[4096] = "";
    stereo_policy_file_choice_entry(name.constData(), entry, sizeof(entry));
    qCWarning(qLcPicture).noquote().nospace() << QFile::decodeName(name) << ": its choice could not be kept in " << QFile::decodeName(entry) << ": " << strerror(code);
    if (name.contains('\n') || QFileInfo(QFile::decodeName(name)).canonicalFilePath().contains(QLatin1Char('\n'))) {
        // the store is a list with a line for each file, by its real path (stereo_policy_set_file_choice())
        return QCoreApplication::translate("Stereo::Picture",
            "A choice cannot be kept for this file, because its name, or the name of a folder it is in, holds a line break. Rename it, then choose again.");
    }
    return QCoreApplication::translate("Stereo::Picture", "The choice for this file cannot be kept: %1.").arg(QString::fromLocal8Bit(strerror(code)));
}
}

Picture::Options Picture::fileChoice(const QString &path)
{
    Options choice = storedChoice(path);
    choice.swapEyes = choice.swapEyes != userSwapEyes(path);
    return choice;
}

bool Picture::hasFileChoice(const QString &path)
{
    const Options choice = fileChoice(path);
    return choice.inputLayout != Layout::None || choice.anaglyph != AnaglyphColorPair::None || choice.view != View::Stereo || choice.swapEyes;
}

bool Picture::setFileChoice(const QString &path, const Options &choice, QString *error)
{
    const QByteArray name = QFile::encodeName(path);
    // A swap an earlier version kept in the file's attribute user.stereo-policy.swap-eyes moves into the store with
    // this choice. Only stereo_policy_set_file_swap_eyes() ever wrote that name, at a person's Swap Eyes, so it is
    // taken out of the file; where the file cannot be changed it stays and the stored swap is kept against it.
    bool legacy = userSwapEyes(path);
    if (legacy && stereo_policy_set_file_swap_eyes(name.constData(), 0) == 0) {
        legacy = false;
    }
    struct stereo_policy_file_choice stored;
    stored.layout = int(choice.inputLayout);
    stored.order = choice.inputOrder == EyeOrder::RightFirst ? STEREO_POLICY_RIGHT_FIRST : STEREO_POLICY_LEFT_FIRST;
    stored.anaglyph = int(choice.anaglyph);
    stored.view = int(choice.view);
    stored.swap_eyes = choice.swapEyes != legacy;
    if (stereo_policy_set_file_choice(name.constData(), &stored) != 0) {
        const int code = errno;
        if (error) {
            *error = notKept(name, code);
        }
        return false;
    }
    dropThumbnails(path);
    return true;
}

bool Picture::adoptSwapEyes(const QString &path, bool swap, QString *error)
{
    const QByteArray name = QFile::encodeName(path);
    struct stereo_policy_file_choice stored;
    const int has = stereo_policy_file_choice(name.constData(), &stored);
    if (has == 1) {
        return true;
    }
    stored = {0, 0, 0, 0, swap != userSwapEyes(path)};
    if (has < 0 || stereo_policy_set_file_choice(name.constData(), &stored) != 0) {
        const int code = errno;
        if (error) {
            *error = notKept(name, code);
        }
        return false;
    }
    dropThumbnails(path);
    return true;
}

Picture::SaveResult Picture::saveFileChoice(const QString &path)
{
    bool found = false;
    storedChoice(path, &found);
    if (!found && !userSwapEyes(path)) {
        return {false, QCoreApplication::translate("Stereo::Picture", "This file has no 3D correction to save.")};
    }
    // The shared save rewrites the descriptor of a JPEG, JPS or MPO file and the sTER chunk of a PNG; say so plainly for
    // any other format instead of a parser's message.
    QFile file(path);
    const QByteArray head = file.open(QIODevice::ReadOnly) ? file.read(8) : QByteArray();
    if (file.isOpen() && !head.startsWith(QByteArray("\xff\xd8", 2)) && head != QByteArray::fromHex("89504e470d0a1a0a")) {
        return {false,
            QCoreApplication::translate("Stereo::Picture", "A correction can be saved into JPEG, JPS, MPO and PNG pictures only, and this file has another format. To have it in a file, save a copy of the picture as JPEG or PNG, choose the correction for the copy and save it there.")};
    }
    file.close();
    // the shared save takes the stored choice itself and clears it when the file carries it
    return saveCorrection(path, {});
}

QStringList Picture::moveFileChoice(const QString &from, const QString &to, QString *error, bool *failed)
{
    QStringList carried;
    const auto note = [](const char *path, void *list) {
        static_cast<QStringList *>(list)->append(QFile::decodeName(path));
    };
    const int moved = stereo_policy_move_file_choice(QFile::encodeName(from).constData(), QFile::encodeName(to).constData(), note, &carried);
    if (failed) {
        *failed = moved < 0;
    }
    if (moved < 0 && error) {
        *error = QCoreApplication::translate("Stereo::Picture", "The 3D choice of this file could not follow it to %1: %2.")
                     .arg(to, QString::fromLocal8Bit(strerror(errno)));
    }
    for (const QString &path : std::as_const(carried)) {
        dropThumbnails(path);
    }
    return carried;
}

void Picture::dropThumbnails(const QString &path)
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QLatin1String("/thumbnails/");
    QSet<QString> names;
    for (const QString &file : {path, canonical}) {
        if (file.isEmpty()) {
            continue;
        }
        // the URI as the desktop's thumbnailers write it (KIO::PreviewJob: the file's URL, QUrl::toEncoded(QUrl::RemovePassword | QUrl::FullyEncoded))
        const QUrl url = QUrl::fromLocalFile(QDir::cleanPath(QFileInfo(file).absoluteFilePath()));
        names.insert(QString::fromLatin1(QCryptographicHash::hash(url.toEncoded(QUrl::RemovePassword | QUrl::FullyEncoded), QCryptographicHash::Md5).toHex()) + QLatin1String(".png"));
    }
    const QStringList sizes = QDir(cache).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &size : sizes) {
        for (const QString &name : std::as_const(names)) {
            QFile::remove(cache + size + QLatin1Char('/') + name);
        }
    }
}

namespace
{
// Why a file gave no picture: log for the category a person's log shows by default, with the whole path, and person, in
// their language, to a caller that asks; a menu shows it after the file's name, so it holds neither name nor path (row 1316).
struct Problem {
    QString log;
    QString person;
};

void sayProblem(const Problem &why, QString *problem)
{
    qCWarning(qLcPicture).noquote() << why.log;
    if (problem) {
        *problem = why.person;
    }
}

// Qt's words for an error, closed as a sentence
QString asSentence(const QString &words) { return words.endsWith(QLatin1Char('.')) ? words : words + QLatin1Char('.'); }

Problem notOpened(const QFile &file)
{
    return {QStringLiteral("%1 could not be opened: %2").arg(file.fileName(), file.errorString()),
        QCoreApplication::translate("Stereo::Picture", "The picture could not be opened: %1").arg(asSentence(file.errorString()))};
}

// What a picture's file says of itself without a decode: its size as shown, and what its reader counts a decode at against
// the allocation limit, in bits a pixel, the least and the most. Unsettled: the most is stated by nobody (Qt, the format or
// the file's own boxes), so that a picture that fits at the least may be too large all the same. A count that was measured is
// no most: other files of the format count more (row 1316, continuation 12; stereo-pictures, unmarked-wide-pictures.md).
struct Extent {
    QSize size;
    int least = 32;
    int most = 32;
    bool unsettled = false;
};

// Whether a file goes on as an XBM does after its two size definitions, the lines Qt's reader takes for them: comments and more
// definitions (a hot spot), then an array whose first value is hexadecimal, which is what that reader looks for next. It says a size
// after the two lines alone, and so of a C header that begins with any two numbers (row 1374)
bool goesOnAsXbm(QFile &file)
{
    static const QRegularExpression picture(
        QStringLiteral(R"(^(?:[^#\n][^\n]*+\n|\n)*+#[^\n]*+\n#[^\n]*+\n)"
                       R"((?:\s++|/\*.*?\*/|//[^\n]*+\n|#define[^\n]*+\n)*+)"
                       R"([A-Za-z_][^\[\];{}=]*+\[[^\];{}=]*+\][^\[\];{}=]*+=\s*+\{(?:\s++|/\*.*?\*/)*+0[xX])"),
        QRegularExpression::DotMatchesEverythingOption);
    return file.seek(0) && picture.match(QString::fromLatin1(file.read(16 * 1024))).hasMatch(); // the reader gives a header 4 KiB
}

Extent extentOf(const QString &path, const QByteArray &knownFormat)
{
    // The size and the depth come from the header, read anew: after a read that failed, a format's reader may have neither
    // left (Qt's PNG reader, row 1316)
    const QByteArray format = knownFormat.isEmpty() ? QImageReader(path).format() : knownFormat;
    QImageReader header(path, format.isEmpty() ? QFileInfo(path).suffix().toLatin1().toLower() : format);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    if (format.isEmpty()) {
        // No reader knows the file as its own. It is asked by its name's ending (a WBMP cut short still says its size so) and,
        // where that says none, once more as an XBM, whose reader decodes a picture to say that it is one and so knows none that
        // it refuses for its size: that size is taken from a file that goes on as an XBM, by its ending too. Counted at Qt's
        // least, 32 bits a pixel; one with no size was refused by none for it
        const QSize named = header.format() == "xbm" ? QSize() : header.size();
        return {named.isValid() || !goesOnAsXbm(file) ? named : QImageReader(path, QByteArrayLiteral("xbm")).size(), 32, 32, false};
    }
    if (format == "heif" || format == "heic" || format == "hej2" || format == "avci") { // one reader, four names
        // Unsettled: its library counts its own planes beside the picture it gives, by the chroma, the depth and the alpha, and
        // its HEVC decoder takes no coded picture of more than 16 MiB. The reader says no size of a picture it refuses: the boxes do
        return {heifShownSize(file), heifSampleBits(file) > 8 ? 64 : 32, 0, true};
    }
    if (format == "avif") {
        // Unsettled: its reader takes the picture whole and cuts it to its clean aperture ('clap') afterwards, and says the cut
        // size; of a file it cannot parse to the end it says none
        return {header.size(), heifSampleBits(file) > 8 ? 64 : 32, 0, true};
    }
    if (format == "jp2" || format == "j2k") {
        // Exact: this reader counts 32 bits for every component the codestream says. A size nobody says is unsettled
        int components = 0;
        const QSize size = jp2Size(file, &components);
        const int bits = std::max(32, components * 32);
        return {size, bits, bits, !size.isValid()};
    }
    if (format == "ico") { // a CUR too
        // Unsettled: its reader says the size and the depth of the entry in the file's directory, 256x256 at the most, and
        // takes a PNG in it whole, as large as that is. The size it says is not told
        return {QSize(), 32, 0, true};
    }
    QSize size = header.size();
    if (format == "gif") {
        // Its reader takes the logical screen (bytes 6 to 9), or the first frame along a side of 0, and says that frame's size
        // where the screen is more than 2000 pixels a side and more than ten times the frame
        const QByteArray screen = file.seek(6) ? file.read(4) : QByteArray();
        if (screen.size() == 4) {
            const int width = qFromLittleEndian<quint16>(screen.constData()), height = qFromLittleEndian<quint16>(screen.constData() + 2);
            size = QSize(width ? width : size.width(), height ? height : size.height());
        }
    }
    if (format == "webp" && !size.isValid()) {
        // Its reader takes an animated picture whole to say its size, so it says none of one it refuses: the file's 'VP8X' chunk
        // does, the canvas' sides less one in 24 bits each (RFC 9649, 2.7). A still one ('VP8 ', 'VP8L') is not taken for that
        const QByteArray chunk = file.seek(12) ? file.read(18) : QByteArray();
        if (chunk.startsWith("VP8X") && chunk.size() == 18) {
            size = QSize(int(qFromLittleEndian<quint32>(chunk.constData() + 11) >> 8) + 1, int(qFromLittleEndian<quint32>(chunk.constData() + 14) >> 8) + 1);
        } else if (!chunk.startsWith("VP8 ") && !chunk.startsWith("VP8L")) {
            return {size, 32, 0, true}; // Unsettled: whether it is animated is not said
        }
    }
    const QImage::Format pixels = header.imageFormat();
    if (pixels != QImage::Format_Invalid) {
        // Exact, what Qt counts: the depth the reader says, but never less than 32 bits a pixel ("The memory requirements are
        // calculated for a minimum of 32 bits per pixel", QImageReader::setAllocationLimit()), so a grey, a palette and a
        // one-bit picture count as large as one in colour
        const int bits = std::max(32, QImage(1, 1, pixels).depth());
        return {size, bits, bits, false};
    }
    if (format == "webp" || format == "jps" || format == "mpo" || format == "gif") {
        return {size, 32, 32, false}; // Exact, 8 bits a sample by the format: WebP (RFC 9649), the JPEG in a JPS and an MPO, GIF
    }
    if (format == "dds") {
        return {size, 32, 128, false}; // No pixel format of a DDS is wider than 128 bits (Microsoft's DXGI_FORMAT, DXGI_FORMAT_R32G32B32A32_FLOAT)
    }
    if (header.supportsOption(QImageIOHandler::Size) && header.supportsOption(QImageIOHandler::ImageFormat)) {
        // A reader that says both of its pictures, and of this one neither (TIFF, JPEG, BMP) or the size alone (a PSD whose colour
        // mode and depth no picture has together): the header is damaged, and no limit would let it be read
        return {size, 32, 32, false};
    }
    // Unsettled: JPEG XL (its frames may be larger than the picture), XCF (so may its layers), Krita and OpenRaster (no size
    // said), camera raw, and any reader that is added and says no pixel format
    return {size, 32, 0, true};
}

Problem notDecoded(const QString &path, const QImageReader &reader)
{
    QString why = QStringLiteral("%1 could not be decoded: %2").arg(path, reader.errorString());
    QString person = QCoreApplication::translate("Stereo::Picture", "The picture could not be read: %1 The file may be damaged.").arg(asSentence(reader.errorString()));
    const Extent extent = extentOf(path, reader.format());
    const qint64 limit = qint64(QImageReader::allocationLimit()) * 1024 * 1024; // 0: none, and then no read fails for its size
    const auto over = [&extent, limit](int bits) {
        return limit > 0 && qint64(extent.size.width()) * extent.size.height() * bits / 8 > limit;
    };
    const bool either = limit > 0 && (extent.unsettled || over(extent.most));
    if (extent.size.isValid()) {
        if (over(extent.least)) {
            person = QCoreApplication::translate("Stereo::Picture",
                "The picture, %1 by %2 pixels, is larger than this program can read. Save a smaller copy with a picture editor and use the copy.")
                         .arg(extent.size.width())
                         .arg(extent.size.height());
        } else if (either) {
            person = QCoreApplication::translate("Stereo::Picture",
                "The picture, %1 by %2 pixels, could not be read: it may be larger than this program can read, or the file may be damaged. If a picture editor opens the file, save a smaller copy there and use the copy.")
                         .arg(extent.size.width())
                         .arg(extent.size.height());
        }
        why += QStringLiteral(" (the picture is %1x%2 pixels, counted at %3 bits a pixel%4; the allocation limit of Qt's image readers in this program is %5 MB)")
                   .arg(extent.size.width())
                   .arg(extent.size.height())
                   .arg(extent.least)
                   .arg(extent.unsettled             ? QStringLiteral(" or more")
                           : extent.most > extent.least ? QStringLiteral(" to %1").arg(extent.most)
                                                        : QString())
                   .arg(QImageReader::allocationLimit());
    } else if (either) {
        person = QCoreApplication::translate("Stereo::Picture",
            "The picture could not be read: it may be larger than this program can read, or the file may be damaged. If a picture editor opens the file, save a smaller copy there and use the copy.");
        why += QStringLiteral(" (the file does not say its size; the allocation limit of Qt's image readers in this program is %1 MB)").arg(QImageReader::allocationLimit());
    }
    return {why, person};
}

// load() with the choices already combined (withFileChoice(), or the save's own rule)
Picture loadWith(const QString &path, const Picture::Options &options, bool overMark, const FileFacts &facts,
    const Picture::DepthOptions &depthOptions, Picture::DepthPicture depthPicture, OutputMode output, QString *problem);
}

Picture Picture::load(const QString &path, const Options &fileOptions, OutputMode output)
{
    return load(path, fileOptions, DepthOptions(), DepthPicture::Shown, output);
}

Picture Picture::load(const QString &path, const Options &fileOptions, const DepthOptions &depthOptions, DepthPicture depthPicture, OutputMode output)
{
    return load(path, fileOptions, depthOptions, depthPicture, output, nullptr);
}

Picture Picture::load(const QString &path, const Options &fileOptions, OutputMode output, QString *problem)
{
    return load(path, fileOptions, DepthOptions(), DepthPicture::Shown, output, problem);
}

Picture Picture::load(const QString &path, const Options &fileOptions, const DepthOptions &depthOptions, DepthPicture depthPicture, OutputMode output,
    QString *problem)
{
    // the person's choice for this file, from the per-file store, with the caller's own
    bool overMark = false;
    FileFacts facts;
    const Options options = withFileChoice(path, fileOptions, &overMark, &facts);
    return loadWith(path, options, overMark, facts, depthOptions, depthPicture, output, problem);
}

Picture shownForSave(const QString &path, const Picture::Options &combined, QString *problem)
{
    // the views' size kept beside the choice, as withFileChoice() reads it; both eyes, whichever one is kept shown
    FileFacts facts;
    stereo_policy_file_views(QFile::encodeName(path).constData(), &facts.views);
    Picture::Options options = combined;
    if (options.view != Picture::View::Mono) {
        options.view = Picture::View::Stereo;
    }
    const bool packing = options.inputLayout != Picture::Layout::None || options.anaglyph != Picture::AnaglyphColorPair::None;
    return loadWith(path, options, packing, facts, {}, Picture::DepthPicture::Shown, OutputMode::Stereo, problem);
}

QImageIOHandler::Transformations Picture::appliedOrientation(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QImageIOHandler::TransformationNone;
    }
    // the reader and the marks as load() takes them, from the header alone
    const QByteArray header = markHeader(file);
    const QByteArray extension = QFileInfo(path).suffix().toLatin1().toLower();
    if (extension == "mpo" || extension == "jps" || extension == "pns" || hasJpsDescriptor(header)) {
        return QImageIOHandler::TransformationNone;
    }
    QImageReader reader(&file);
    const QImageIOHandler::Transformations turn = reader.transformation();
    if (turn == QImageIOHandler::TransformationNone) {
        return turn;
    }
    const QByteArray format = reader.format();
    if (format == "jxl") {
        // a marked JPEG XL is handed over as presented too (its reader applies the orientation)
        return turn;
    }
    const QString metadata = reader.text(QStringLiteral("Stereo3DLayout"));
    const bool marked = !metadata.isEmpty() || (format == "png" && pngStereoChunk(header));
    return marked || hasSecondImage(reader.imageCount(), format, metadata) ? QImageIOHandler::TransformationNone : turn;
}

namespace
{
Picture loadWith(const QString &path, const Picture::Options &options, bool overMark, const FileFacts &facts,
    const Picture::DepthOptions &depthOptions, Picture::DepthPicture depthPicture, OutputMode output, QString *problem)
{
    using View = Picture::View;
    using DepthPicture = Picture::DepthPicture;
    if (problem) {
        problem->clear();
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        sayProblem(notOpened(file), problem);
        return {};
    }
    const QByteArray header = markHeader(file);
    const QByteArray extension = QFileInfo(path).suffix().toLatin1().toLower();
    QImageReader reader(&file,
        extension == "mpo"             ? extension
            : hasJpsDescriptor(header) ? QByteArray("jps")
            : extension == "jps"       ? extension
                                       : QByteArray());
    QString metadata = reader.text(QStringLiteral("Stereo3DLayout"));
    const QByteArray detectedFormat = reader.format();
    const QByteArray format = extension == "jps" || extension == "mpo" || extension == "pns" ? extension : detectedFormat;
    // A JPEG XL reader keeps the orientation for the caller (KImageFormats' jxl.cpp): a marked one gives its views from
    // the picture as presented (ISO/IEC 18181-1:2024 D.3.2). An unmarked picture of any format is judged as it is shown,
    // after the file's own orientation (row 1318): decoded as stored and turned by it (turnedAsShown()), so a mark a
    // reader gives only with the picture is read first and a marked file is read as before. A HEIF's reader keeps
    // the orientation for the caller too; an AVIF's hands over the picture already turned (no transformation left to apply).
    if (detectedFormat == "jxl") {
        if (metadata.isEmpty()) {
            metadata = jxlFileLayout(path, presentedSize(reader));
        }
        reader.setAutoTransform(!metadata.isEmpty());
    }
    const QImageIOHandler::Transformations turn = reader.autoTransform() ? QImageIOHandler::TransformationNone : reader.transformation();
    const int imageCount = reader.imageCount();
    QImage image = reader.read();
    if (image.isNull()) {
        // Not decoded whole (Qt's allocation limit, a damaged file): no picture, as before row 1316, and the person's
        // program is told why (a reduced decode handed over as the picture would be a silent substitute; loadPair(),
        // which is asked for a small picture, reads one).
        sayProblem(notDecoded(path, reader), problem);
        return {};
    }
    if (metadata.isEmpty()) {
        metadata = image.text(QStringLiteral("Stereo3DLayout"));
    }
    if (turn != QImageIOHandler::TransformationNone && metadata.isEmpty() && format != "jps" && format != "mpo" && format != "pns"
        && !hasSecondImage(imageCount, format, metadata)) {
        image = turnedAsShown(image, turn);
    }
    const QImage shown = image;
    QImage second;
    const bool indexed = metadata.startsWith(QLatin1String("multiView")) && !reader.text(QStringLiteral("Stereo3DViewIndices")).isEmpty()
        && options.view != View::Mono;
    if (indexed) {
        const auto indices = stereoViewIndices(reader);
        if (!indices || !reader.jumpToImage(indices->first)) {
            Picture result;
            result.original = shown;
            return result;
        }
        image = reader.read();
        if (reader.jumpToImage(indices->second)) {
            second = reader.read();
        }
    } else if (hasSecondImage(imageCount, format, metadata) && reader.jumpToImage(1)) {
        second = reader.read();
    }
    QImage original;
    if (metadata == QLatin1String("depthSeparate") && depthPicture == DepthPicture::Original && imageCount >= 3 && reader.jumpToImage(2)) {
        original = reader.read();
    }
    Picture result = fromImagesComparing(image, second, metadata, format, header, options, output, depthOptions, original, overMark, facts);
    if (indexed && options.view == View::Stereo) {
        result.original = shown;
    }
    return result;
}
}

Picture loadPairWith(const QString &path, const QSize &bound, const Picture::Options &fileOptions, const Picture::DepthOptions &depthOptions,
    Picture::DepthPicture depthPicture, bool viewAside, QString *problem = nullptr);

Picture Picture::loadPair(const QString &path, const QSize &bound, const Options &fileOptions, QString *problem)
{
    return loadPairWith(path, bound, fileOptions, DepthOptions(), DepthPicture::Shown, false, problem);
}

Picture Picture::loadPair(const QString &path, const QSize &bound, const Options &fileOptions)
{
    return loadPair(path, bound, fileOptions, DepthOptions(), DepthPicture::Shown);
}

Picture Picture::loadPair(
    const QString &path, const QSize &bound, const Options &fileOptions, const DepthOptions &depthOptions, DepthPicture depthPicture)
{
    return loadPairWith(path, bound, fileOptions, depthOptions, depthPicture, false);
}

bool pairLeavingViewAside(const QString &path, QString *problem)
{
    return loadPairWith(path, QSize(256, 256), {}, {}, Picture::DepthPicture::Shown, true, problem).isStereo();
}

// loadPair(); viewAside leaves the person's view of the file aside (Not 3D, one eye): the file as its marks, the person's
// packing and swap, its shape and its halves show it.
Picture loadPairWith(const QString &path, const QSize &bound, const Picture::Options &fileOptions, const Picture::DepthOptions &depthOptions,
    Picture::DepthPicture depthPicture, bool viewAside, QString *problem)
{
    using Options = Picture::Options;
    using View = Picture::View;
    using Layout = Picture::Layout;
    using DepthPicture = Picture::DepthPicture;
    if (problem) {
        problem->clear();
    }
    bool overMark = false;
    FileFacts facts;
    Options options = withFileChoice(path, fileOptions, &overMark, &facts);
    if (viewAside) {
        options.view = View::Stereo;
        facts.kept = false;
    }
    QFile file(path);
    if (bound.isEmpty() || options.view == View::Mono) {
        return {};
    }
    if (!file.open(QIODevice::ReadOnly)) {
        sayProblem(notOpened(file), problem);
        return {};
    }
    const QByteArray header = markHeader(file);
    const QByteArray extension = QFileInfo(path).suffix().toLatin1().toLower();
    QImageReader reader(&file,
        extension == "mpo"             ? extension
            : hasJpsDescriptor(header) ? QByteArray("jps")
            : extension == "jps"       ? extension
                                       : QByteArray());
    QString metadata = reader.text(QStringLiteral("Stereo3DLayout"));
    const QByteArray format = extension == "jps" || extension == "mpo" || extension == "pns" ? extension : reader.format();
    // a marked JPEG XL gives its views from the picture as presented; an unmarked picture of any format is judged as it is
    // shown, after the file's own orientation, as load() and Gwenview judge it (row 1318): its shape as shown, and the
    // picture decoded as stored and turned (turnedAsShown())
    if (format == "jxl") {
        if (metadata.isEmpty()) {
            metadata = jxlFileLayout(path, presentedSize(reader));
        }
        reader.setAutoTransform(!metadata.isEmpty());
    }
    const QImageIOHandler::Transformations turn = reader.autoTransform() ? QImageIOHandler::TransformationNone : reader.transformation();
    const int imageCount = reader.imageCount();
    const bool multiView = hasSecondImage(imageCount, format, metadata);
    const Decision decision = decide(metadata, format, header, multiView, options, overMark, facts.kept);
    const QSize size = (format == "jxl" && !metadata.isEmpty()) || decision.pixels ? presentedSize(reader) : reader.size();
    if (decision.pixels ? decision.panorama || (size.isValid() && !pairByShape(size)) : decision.packing == Layout::None) {
        if (decision.pixels) {
            logShape(size, false, decision.panorama);
        }
        return {};
    }
    // A packed picture holds two views in either direction, so each image is decoded to fit twice the bound. Interleaved,
    // checkerboard and quincunx views are taken from the picture's own pixels, so those are decoded at their size, and so is
    // an unmarked picture in the shape of a pair: its halves are compared from the sample the viewer makes of the whole
    // decode (twoPicturesSample()), and a smaller decode (JPEG's scaled decoding) would make another sample, whose verdict
    // could differ from the viewer's (row 1311).
    const QSize limit = bound * 2;
    const bool ownSize = decision.packing == Layout::Rows || decision.packing == Layout::Columns || decision.packing == Layout::Checkerboard
        || decision.packing == Layout::SideBySideQuincunx || decision.halves;
    const auto read = [&reader, &limit, &ownSize](const QSize &size) {
        if (!ownSize && size.isValid() && reader.supportsOption(QImageIOHandler::ScaledSize)
            && (size.width() > limit.width() || size.height() > limit.height() || reader.format() == "svg" || reader.format() == "svgz")) {
            QSize scaled = size.scaled(limit, Qt::KeepAspectRatio);
            scaled = QSize(qMax(2, scaled.width() & ~1), qMax(2, scaled.height() & ~1));
            reader.setScaledSize(scaled);
        }
        return reader.read();
    };
    // the handler scales the picture as stored: a turned picture is asked for its stored size
    QImage image = read(turn != QImageIOHandler::TransformationNone ? reader.size() : size);
    if (image.isNull() && decision.halves) {
        // The whole picture could not be decoded for its halves (Qt's allocation limit, a damaged file): it is read again,
        // scaled by the format's handler where it can be (secondReadSize(): as large as the thumbnail needs, its halves at
        // least as wide as the halves' sample), and the halves are compared from that, as load() does (row 1316); a
        // second decode with narrower halves leaves the shape to decide, and the log says which and why.
        facts.notWhole = reader.errorString();
        file.seek(0);
        reader.setDevice(&file);
        if (size.isValid() && reader.supportsOption(QImageIOHandler::ScaledSize)) {
            // the handler scales the picture as stored, before any turn (QImageReader::read()); the size is the shown one's
            const QSize scaled = secondReadSize(size, limit);
            reader.setScaledSize(turn.testFlag(QImageIOHandler::TransformationRotate90) ? scaled.transposed() : scaled);
        }
        image = reader.read();
    }
    if (image.isNull()) {
        sayProblem(notDecoded(path, reader), problem);
        return {};
    }
    if (metadata.isEmpty()) {
        metadata = image.text(QStringLiteral("Stereo3DLayout"));
    }
    if (turn != QImageIOHandler::TransformationNone && metadata.isEmpty() && format != "jps" && format != "mpo" && format != "pns"
        && !multiView) {
        image = turnedAsShown(image, turn);
    }
    const QImage shown = image;
    QImage second;
    const bool indexed = metadata.startsWith(QLatin1String("multiView")) && !reader.text(QStringLiteral("Stereo3DViewIndices")).isEmpty();
    if (indexed) {
        const auto indices = stereoViewIndices(reader);
        if (!indices || !reader.jumpToImage(indices->first)) {
            return {};
        }
        image = read(reader.size());
        if (reader.jumpToImage(indices->second)) {
            second = read(reader.size());
        }
    } else if (multiView && reader.jumpToImage(1)) {
        second = read(reader.size());
    }
    QImage original;
    if (metadata == QLatin1String("depthSeparate") && depthPicture == DepthPicture::Original && imageCount >= 3 && reader.jumpToImage(2)) {
        original = read(reader.size());
    }
    // the guess of a packing without a size goes by the file's own frame (as shown, for an unmarked picture), not by the
    // smaller decode
    facts.frame = turn != QImageIOHandler::TransformationNone ? presentedSize(reader) : size;
    Picture result = fromImagesComparing(image, second, metadata, format, header, options, OutputMode::Unknown, depthOptions, original, overMark, facts);
    if (indexed && options.view == View::Stereo) {
        result.original = shown;
    }
    if (!result.isStereo()) {
        return {};
    }
    // A thumbnail is a picture made smaller: each view is scaled once to the shape it is shown at (a half size view
    // wider or taller than its samples, row 747), and is then shown as it is.
    const QSize view = result.oneViewSize();
    const QSize eye = view.scaled(QSize(bound.width() / 2, bound.height()), Qt::KeepAspectRatio);
    if (view != result.left.size() || result.left.width() > eye.width() || result.left.height() > eye.height()
        || result.right.size() != result.left.size()) {
        result.left = result.left.scaled(eye, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        result.right = result.right.scaled(eye, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        setShownSize(result.left, eye);
        setShownSize(result.right, eye);
    }
    return result;
}

namespace
{
// fromImages(), with the depth options
Picture fromImagesComparing(const QImage &input, const QImage &second, const QString &metadata, const QByteArray &format, const QByteArray &header,
    const Picture::Options &options, OutputMode output, const Picture::DepthOptions &depthOptions, const QImage &depthPicture, bool overMark,
    const FileFacts &facts)
{
    // the size a view is shown at is the layer's own word (viewsize_p.h): a text of that name in a file says nothing
    QImage image = input;
    if (!image.text(oneViewSizeKey).isEmpty()) {
        image.setText(oneViewSizeKey, QString());
    }
    // JPEG XL has no field of its own: the JXLStereo property in its XMP boxes (jxlmark_p.h), read here from the bytes
    // at hand; load() and loadPair() read the whole file first.
    if (metadata.isEmpty() && format == "jxl" && !image.isNull()) {
        QString reason;
        const QString word = jxlStereoLayout(readJxlMark(header), image.size(), &reason);
        if (!reason.isEmpty()) {
            qCDebug(qLcPicture).noquote() << "a JPEG XL picture is shown as authored:" << reason;
        }
        if (!word.isEmpty()) {
            return fromImagesComparing(image, second, word, format, header, options, output, depthOptions, depthPicture, overMark, facts);
        }
    }
    using Layout = Picture::Layout;
    using EyeOrder = Picture::EyeOrder;
    using Source = Picture::Source;
    using View = Picture::View;
    using AnaglyphColorPair = Picture::AnaglyphColorPair;
    Picture result;
    result.original = image;
    if (image.isNull() || options.view == View::Mono) {
        return result;
    }
    Decision decision = decide(metadata, format, header, !second.isNull(), options, overMark, facts.kept);
    // A picture that could not be decoded whole is judged on the file's own shape, and its halves are compared from the
    // second decode when each half of it is as wide as the halves' sample (row 1316).
    const bool secondDecode = !facts.notWhole.isEmpty();
    const QSize own = secondDecode && facts.frame.isValid() ? facts.frame : image.size();
    const bool halvesSampled = !secondDecode || image.width() / 2 >= STEREO_POLICY_TWO_PICTURES_VIEW;
    if (decision.pixels && (!decision.halves || !halvesSampled)) {
        // The halves not asked (one eye kept, the .pns name) or not comparable (no whole decode, and a second one with
        // narrower halves): the colours, then the shape, as before row 1311.
        const bool shape = !decision.panorama && pairByShape(own);
        decision.anaglyph = Picture::detectAnaglyph(image);
        if (decision.anaglyph != AnaglyphColorPair::None) {
            decision.source = Source::Detection;
        } else if (shape) {
            decision.packing = Layout::SideBySide;
            decision.source = Source::Shape;
        }
        const QString why = !decision.halves ? (format == "pns" ? QStringLiteral("is a side by side pair by its shape (its .pns name says a pair: the halves are not asked)")
                                                                : QStringLiteral("is a side by side pair by its shape (one eye is kept for the file: the halves are not asked)"))
                                             : QStringLiteral("pair by shape: the halves were not compared (the whole picture could not be decoded: %1)").arg(facts.notWhole);
        logNotAsked(own, decision.panorama, shape, decision.anaglyph, why);
    } else if (decision.pixels) {
        // The shape, then the halves (twoPictures(), row 1311): halves that match are views of one scene, a pair, and the
        // colour test does not overrule them (row 1314: real pairs were taken for red-cyan pictures). Where the halves are
        // two pictures, or too little to compare, or the shape is not a pair's, the colour test runs first, as before.
        const bool shape = !decision.panorama && pairByShape(own);
        const TwoPictures halves = shape ? twoPictures(image) : TwoPictures();
        if (shape && halves.verdict == STEREO_POLICY_TWO_PICTURES_MATCH) {
            decision.packing = Layout::SideBySide;
            decision.source = Source::Shape;
        } else {
            decision.anaglyph = Picture::detectAnaglyph(image);
            if (decision.anaglyph != AnaglyphColorPair::None) {
                decision.source = Source::Detection;
            } else if (shape && halves.verdict != STEREO_POLICY_TWO_PICTURES_TWO) {
                // too little to compare (or not compared): a doubt stays a pair
                decision.packing = Layout::SideBySide;
                decision.source = Source::Shape;
            }
        }
        logPixels(own, decision.panorama, shape, halves, decision.anaglyph,
            secondDecode ? QStringLiteral("(the sample is from a second decode at %1x%2: the whole picture could not be decoded: %3)")
                               .arg(image.width())
                               .arg(image.height())
                               .arg(facts.notWhole)
                         : QString());
    }
    if (decision.packing == Layout::None && decision.anaglyph == AnaglyphColorPair::None) {
        result.source = decision.source;
        return result;
    }
    const Layout packing = decision.packing;
    const EyeOrder order = decision.order;
    const Source source = decision.source;
    const auto anaglyph = decision.anaglyph;
    if (anaglyph != AnaglyphColorPair::None) {
        // The original anaglyph is already encoded for glasses on this output.
        if (output != OutputMode::Stereo) {
            result.source = source;
            result.anaglyph = anaglyph;
            return result;
        }
        result = Picture::fromAnaglyph(image, anaglyph);
        if (order == EyeOrder::RightFirst)
            result = result.swapped();
    } else if (packing == Layout::DepthSeparate) {
        // the depth map is the file's second image
        const QString depthMark = image.text(QStringLiteral("Stereo3DDepth")).isEmpty() ? second.text(QStringLiteral("Stereo3DDepth"))
                                                                                        : image.text(QStringLiteral("Stereo3DDepth"));
        // the views drawn from the picture the user chose (the shown picture, or the original before the camera's
        // effects), the 2D picture staying the shown one
        const QImage source = depthPicture.isNull() ? image : depthPicture.scaled(image.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        result = second.isNull() ? Picture() : Picture::fromDepth(source, second, depthMark, depthOptions);
        result.layout = result.isStereo() ? packing : Layout::None;
    } else if (packing == Layout::MultiView) {
        result.left = image;
        result.right = second;
        result.layout = packing;
        if (order == EyeOrder::RightFirst)
            result = result.swapped();
    } else if (source == Source::FileMark && (format == "png" || format == "pns") && packing == Layout::SideBySide) {
        result = unpackPng(image, order);
    } else {
        result = unpackWithDepth(image, packing, order, depthOptions);
    }
    // A packing the person gave a picture without a mark is a packing without a size (row 747): its views are half when
    // the frame has a single picture's shape, the guess of a mark without a size (stereo_policy_video_views_by_shape(),
    // 5:4 to 12:5), unless the person keeps the other size for the file. A half size view keeps its samples; it carries
    // the size it is shown at, twice its width or height, for whoever shows it (Picture::oneViewSize(), cropEyes()).
    if (decision.unmarked && source == Source::User && (packing == Layout::SideBySide || packing == Layout::TopAndBottom) && result.isStereo()) {
        const QSize frame = facts.frame.isValid() ? facts.frame : image.size();
        const bool half = facts.views == STEREO_POLICY_VIEWS_HALF
            || (facts.views != STEREO_POLICY_VIEWS_FULL && stereo_policy_video_views_by_shape(frame.width(), frame.height(), int(packing)) == 0);
        if (half) {
            const QSize view = packing == Layout::SideBySide ? QSize(2 * result.left.width(), result.left.height())
                                                             : QSize(result.left.width(), 2 * result.left.height());
            setShownSize(result.left, view);
            setShownSize(result.right, view);
            qCDebug(qLcPicture).noquote() << "a packing chosen for a picture without a mark: half size views, each" << result.left.size()
                                          << "shown at" << view << (facts.views == STEREO_POLICY_VIEWS_HALF ? "(the person's word)" : "(the guess)");
        }
    }
    result.original = image;
    result.source = source;
    result.anaglyph = anaglyph;
    if (options.swapEyes)
        result = result.swapped();
    if (result.isStereo() && (options.view == View::LeftOnly || options.view == View::RightOnly)) {
        result.original = options.view == View::LeftOnly ? result.left : result.right;
        result.left = {};
        result.right = {};
        result.layout = Layout::None;
    }
    return result;
}
}

namespace
{
Picture readerPicture(QImageReader &reader, const QImage &primary, const QString &metadata, const QByteArray &format, const QByteArray &header,
    const Picture::Options &options, OutputMode output, bool overMark, const FileFacts &facts = {});
}

Picture Picture::fromReader(QImageReader &reader, const QImage &primary, const QString &metadata, const QByteArray &format, const QByteArray &header,
    const Options &options, OutputMode output)
{
    return readerPicture(reader, primary, metadata, format, header, options, output, false);
}

Picture Picture::fromReader(const QString &path, QImageReader &reader, const QImage &primary, const QString &metadata, const QByteArray &format,
    const QByteArray &header, const Options &fileOptions, OutputMode output)
{
    bool overMark = false;
    FileFacts facts;
    const Options options = withFileChoice(path, fileOptions, &overMark, &facts);
    // the marks from all of the file's header, where the viewer read a part of it, and a JPEG XL's from all its boxes, as
    // load() reads them (row 1316: a box may come after the codestream)
    const QString mark = metadata.isEmpty() && format == "jxl" ? jxlFileLayout(path, presentedSize(reader)) : metadata;
    return readerPicture(reader, primary, mark, format, completedHeader(header, path), options, output, overMark, facts);
}

Picture Picture::fromImages(const QString &path, const QImage &image, const QImage &second, const QString &metadata, const QByteArray &format,
    const QByteArray &header, const Options &fileOptions, OutputMode output)
{
    bool overMark = false;
    FileFacts facts;
    const Options options = withFileChoice(path, fileOptions, &overMark, &facts);
    return fromImagesComparing(image, second, metadata, format, header, options, output, {}, {}, overMark, facts);
}

namespace
{
using View = Picture::View;
Picture readerPicture(QImageReader &reader, const QImage &primary, const QString &metadata, const QByteArray &format, const QByteArray &header,
    const Picture::Options &options, OutputMode output, bool overMark, const FileFacts &facts)
{
    QImage first = primary;
    QImage second;
    // An unmarked picture is judged as it is shown (row 1318): a viewer's reader that kept the stored orientation (Qt's
    // default) hands over the picture as stored, which is turned here by the file's own orientation, as load() turns it.
    const bool multiView = hasSecondImage(reader.imageCount(), format, metadata);
    if (!reader.autoTransform() && metadata.isEmpty() && format != "jps" && format != "mpo" && format != "pns" && !multiView
        && !(format == "png" && pngStereoChunk(header)) && !(format == "jxl" && readJxlMark(header).state != JxlMark::State::Absent)) {
        first = turnedAsShown(primary, reader.transformation());
    }
    const bool indexed = metadata.startsWith(QLatin1String("multiView")) && !reader.text(QStringLiteral("Stereo3DViewIndices")).isEmpty()
        && options.view != View::Mono;
    if (indexed) {
        const auto indices = stereoViewIndices(reader);
        if (!indices || !reader.jumpToImage(indices->first)) {
            Picture result;
            result.original = primary;
            return result;
        }
        first = reader.read();
        if (reader.jumpToImage(indices->second)) {
            second = reader.read();
        }
    } else if (multiView && reader.jumpToImage(1)) {
        second = reader.read();
    }
    Picture result = fromImagesComparing(first, second, metadata, format, header, options, output, {}, {}, overMark, facts);
    if (indexed && options.view == View::Stereo) {
        result.original = primary;
    }
    return result;
}
}

Picture Picture::fromImages(const QImage &image, const QImage &second, const QString &metadata, const QByteArray &format, const QByteArray &header,
    const Options &options, OutputMode output)
{
    return fromImagesComparing(image, second, metadata, format, header, options, output);
}

Picture Picture::fromImages(const QImage &image, const QImage &second, const QString &metadata, const QByteArray &format, const QByteArray &header,
    const Options &options, const DepthOptions &depthOptions, OutputMode output)
{
    return fromImagesComparing(image, second, metadata, format, header, options, output, depthOptions);
}

namespace
{
// One view of an interleaved, checkerboard or quincunx-sampled picture at the size of the whole frame, as a display
// upconverts it (H.264 and H.265 Table D-8; H.264 V15, 08/2024 numbers it D-8, V16, 06/2026 D-9): the samples of the view stay
// where they are, and each missing one is the mean of its two neighbours across the interleaving. phase is the first row,
// column or checker of the view. A quincunx half holds the samples of a full-width view taken on even columns of even rows and odd columns of odd
// rows, both views alike (FFmpeg's AV_STEREO3D_SIDEBYSIDE_QUINCUNX).
QImage upconverted(const QImage &frame, Picture::Layout layout, int phase)
{
    const QImage source = frame.convertToFormat(QImage::Format_RGBA8888);
    const bool quincunx = layout == Picture::Layout::SideBySideQuincunx;
    const int width = quincunx ? source.width() * 2 : source.width();
    const int height = source.height();
    const auto own = [layout, phase](int x, int y) {
        if (layout == Picture::Layout::Rows)
            return y % 2 == phase;
        if (layout == Picture::Layout::Columns)
            return x % 2 == phase;
        return (x + y) % 2 == phase;
    };
    const auto sample = [&source, quincunx](int x, int y) { return source.constScanLine(y) + 4 * (quincunx ? x / 2 : x); };
    QImage view(width, height, QImage::Format_RGBA8888);
    for (int y = 0; y < height; ++y) {
        uchar *out = view.scanLine(y);
        for (int x = 0; x < width; ++x) {
            if (own(x, y)) {
                std::copy_n(sample(x, y), 4, out + 4 * x);
                continue;
            }
            const bool rows = layout == Picture::Layout::Rows;
            const QPoint before = rows ? QPoint(x, y - 1) : QPoint(x - 1, y);
            const QPoint after = rows ? QPoint(x, y + 1) : QPoint(x + 1, y);
            const bool hasBefore = before.x() >= 0 && before.y() >= 0;
            const bool hasAfter = after.x() < width && after.y() < height;
            const uchar *first = sample(hasBefore ? before.x() : after.x(), hasBefore ? before.y() : after.y());
            const uchar *second = sample(hasAfter ? after.x() : before.x(), hasAfter ? after.y() : before.y());
            for (int channel = 0; channel < 4; ++channel)
                out[4 * x + channel] = uchar((first[channel] + second[channel] + 1) / 2);
        }
    }
    return view;
}
}

namespace
{
Picture unpackWithDepth(const QImage &image, Picture::Layout layout, Picture::EyeOrder order, const Picture::DepthOptions &depthOptions)
{
    using Layout = Picture::Layout;
    using EyeOrder = Picture::EyeOrder;
    Picture result;
    result.layout = layout;
    if (layout == Layout::SideBySideQuincunx && image.width() % 2 == 0 && image.width() >= 2) {
        const int width = image.width() / 2;
        result.left = upconverted(image.copy(0, 0, width, image.height()), layout, 0);
        result.right = upconverted(image.copy(width, 0, width, image.height()), layout, 0);
    } else if ((layout == Layout::Rows && image.height() >= 2) || (layout == Layout::Columns && image.width() >= 2)
        || (layout == Layout::Checkerboard && image.width() >= 2)) {
        result.left = upconverted(image, layout, 0);
        result.right = upconverted(image, layout, 1);
    } else if (layout == Layout::SideBySide || layout == Layout::TopAndBottom) {
        const QString separationText = image.text(QStringLiteral("Stereo3DJpsSeparation"));
        bool ok = true;
        const int separation = separationText.isEmpty() ? 0 : separationText.toInt(&ok);
        const bool side = layout == Layout::SideBySide;
        const int size = (side ? image.width() : image.height()) - separation;
        if (!ok || separation < 0 || separation > 255 || size < 2 || size % 2) {
            result.layout = Layout::None;
            result.original = image;
            return result;
        }
        if (side) {
            const int width = size / 2;
            result.left = image.copy(0, 0, width, image.height());
            result.right = image.copy(width + separation, 0, width, image.height());
        } else {
            const int height = size / 2;
            result.left = image.copy(0, 0, image.width(), height);
            result.right = image.copy(0, height + separation, image.width(), height);
        }
    } else if (layout >= Layout::DepthSideBySide && layout <= Layout::DepthBackground) {
        // a picture and its depth in one frame: the views are drawn, so the order is where the picture is
        const QString depthMark = image.text(QStringLiteral("Stereo3DDepth"));
        const int w = image.width(), h = image.height();
        Picture drawn;
        if (layout == Layout::DepthSideBySide && w % 2 == 0 && w >= 2) {
            const QImage first = image.copy(0, 0, w / 2, h), second = image.copy(w / 2, 0, w / 2, h);
            drawn = order == EyeOrder::LeftFirst ? Picture::fromDepth(first, second, depthMark, depthOptions)
                                                 : Picture::fromDepth(second, first, depthMark, depthOptions);
        } else if (layout == Layout::DepthTopAndBottom && h % 2 == 0 && h >= 2) {
            const QImage first = image.copy(0, 0, w, h / 2), second = image.copy(0, h / 2, w, h / 2);
            drawn = order == EyeOrder::LeftFirst ? Picture::fromDepth(first, second, depthMark, depthOptions)
                                                 : Picture::fromDepth(second, first, depthMark, depthOptions);
        } else if (layout == Layout::DepthGraphics && h % 4 == 0 && h >= 4) {
            const int q = h / 4;
            drawn = Picture::fromDepth(image.copy(0, 0, w, q), image.copy(0, q, w, q), depthMark, depthOptions, image.copy(0, 2 * q, w, q),
                image.copy(0, 3 * q, w, q), false);
        } else if (layout == Layout::DepthBackground && w % 2 == 0 && h % 2 == 0 && w >= 2 && h >= 2) {
            const int hw = w / 2, hh = h / 2;
            drawn = Picture::fromDepth(image.copy(0, 0, hw, hh), image.copy(hw, 0, hw, hh), depthMark, depthOptions, image.copy(0, hh, hw, hh),
                image.copy(hw, hh, hw, hh), true);
        }
        if (drawn.isStereo()) {
            result.left = drawn.left;
            result.right = drawn.right;
        } else {
            result.layout = Layout::None;
        }
        result.original = image;
        return result;
    } else {
        result.layout = Layout::None;
    }
    result.original = image;
    return order == EyeOrder::RightFirst ? result.swapped() : result;
}

}

Picture Picture::fromPackedImage(const QImage &image, Layout layout, EyeOrder order) { return unpackWithDepth(image, layout, order, {}); }

Picture Picture::fromViewsInTurn(const QImage &first, const QImage &second, EyeOrder order)
{
    Picture result;
    result.original = first;
    if (first.isNull() || second.isNull() || first.size() != second.size()) {
        return result;
    }
    result.left = order == EyeOrder::RightFirst ? second : first;
    result.right = order == EyeOrder::RightFirst ? first : second;
    result.layout = Layout::FrameSequential;
    return result;
}

namespace
{
// An image as planes for libstereo-dibr: RGBA, 8 or 16 bits a sample.
struct Planes {
    int bytes = 1;
    std::vector<uint8_t> data[4];
    stereo_dibr_picture picture {};
};

void toPlanes(const QImage &image, Planes &planes, bool wide)
{
    const QImage source = image.convertToFormat(wide ? QImage::Format_RGBA64 : QImage::Format_RGBA8888);
    const int w = source.width(), h = source.height();
    planes.bytes = wide ? 2 : 1;
    planes.picture.width = w;
    planes.picture.height = h;
    planes.picture.nb_planes = 4;
    for (int k = 0; k < 4; k++) {
        planes.data[k].assign(size_t(w) * h * planes.bytes, 0);
        planes.picture.plane[k] = { planes.data[k].data(), ptrdiff_t(w) * planes.bytes, planes.bytes, 0, 0, k == 3 ? (wide ? 65535u : 255u) : 0u };
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            for (int k = 0; k < 4; k++) {
                if (wide)
                    reinterpret_cast<uint16_t *>(planes.data[k].data())[size_t(y) * w + x]
                        = reinterpret_cast<const uint16_t *>(source.constScanLine(y))[4 * x + k];
                else
                    planes.data[k][size_t(y) * w + x] = source.constScanLine(y)[4 * x + k];
            }
        }
    }
}

QImage fromPlanes(const Planes &planes)
{
    const int w = planes.picture.width, h = planes.picture.height;
    const bool wide = planes.bytes == 2;
    QImage image(w, h, wide ? QImage::Format_RGBA64 : QImage::Format_RGBA8888);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            for (int k = 0; k < 4; k++) {
                if (wide)
                    reinterpret_cast<uint16_t *>(image.scanLine(y))[4 * x + k]
                        = reinterpret_cast<const uint16_t *>(planes.data[k].data())[size_t(y) * w + x];
                else
                    image.scanLine(y)[4 * x + k] = planes.data[k][size_t(y) * w + x];
            }
        }
    }
    return image;
}

// A depth map as one plane of samples: 16 bits when the image has more than 8 a channel.
QImage depthPlane(const QImage &depth)
{
    const bool wide = depth.format() == QImage::Format_Grayscale16 || depth.depth() >= 48;
    return depth.convertToFormat(wide ? QImage::Format_Grayscale16 : QImage::Format_Grayscale8);
}
}

Picture Picture::fromDepth(const QImage &picture, const QImage &depth, const QString &depthMark, const DepthOptions &options, const QImage &layer,
    const QImage &layerDepth, bool layerIsBackground)
{
    Picture result;
    result.original = picture;
    if (picture.isNull() || depth.isNull() || (!layer.isNull() && (layer.size() != picture.size() || layerDepth.isNull()))) {
        return result;
    }
    const QImage plane = depthPlane(depth);
    const int bits = plane.format() == QImage::Format_Grayscale16 ? 16 : 8;

    // what the samples mean: the mark, over the options' range, screen and shift
    stereo_depth_convention convention {};
    convention.kind = STEREO_DEPTH_NEARNESS;
    convention.bits = bits;
    convention.zero = options.zero;
    convention.range = options.range;
    convention.shift = options.shift;
    uint16_t model[65];
    int nbModel = 0;
    if (!depthMark.isEmpty() && stereo_depth_read_mark(depthMark.toUtf8().constData(), &convention, model, &nbModel) < 0) {
        return result;
    }
    convention.bits = bits;
    std::vector<uint16_t> lut;
    if (convention.kind == STEREO_DEPTH_NONLINEAR_DISPARITY && nbModel >= 3) {
        lut.resize(size_t(1) << bits);
        if (stereo_depth_nonlinear_lut(model, nbModel, bits, lut.data()) == 0)
            convention.lut = lut.data();
    }
    std::vector<float> table(size_t(1) << bits);
    if (stereo_depth_parallax_table(&convention, picture.width(), table.data()) < 0) {
        return result;
    }

    const bool wide = picture.depth() > 32;
    Planes in, left, right, second;
    toPlanes(picture, in, wide);
    toPlanes(picture, left, wide);
    toPlanes(picture, right, wide);
    const stereo_dibr_depth depthMap { plane.constBits(), plane.bytesPerLine(), bits / 8, plane.width(), plane.height() };
    stereo_dibr_params params;
    stereo_dibr_params_default(&params);
    params.view = options.view == DepthOptions::View::Center ? STEREO_DIBR_VIEW_CENTER : STEREO_DIBR_VIEW_LEFT;
    params.warp = int(options.warp);
    params.fill = int(options.fill);
    params.smooth = options.smooth ? STEREO_DIBR_SMOOTH_ASYMMETRIC_GAUSSIAN : STEREO_DIBR_SMOOTH_OFF;
    params.sigma_h = options.sigmaH;
    params.sigma_v = options.sigmaV;
    params.radius = options.radius;

    stereo_dibr *dibr = stereo_dibr_alloc();
    int ret = -2;
    if (dibr && layer.isNull()) {
        ret = stereo_dibr_render(dibr, &params, table.data(), int(table.size()), &in.picture, &depthMap, &left.picture, &right.picture);
    } else if (dibr) {
        toPlanes(layer, second, wide);
        const QImage layerPlane = depthPlane(layerDepth).convertToFormat(plane.format());
        const stereo_dibr_depth layerMap { layerPlane.constBits(), layerPlane.bytesPerLine(), bits / 8, layerPlane.width(), layerPlane.height() };
        // a layer's samples of 0 hold nothing: no background there, no graphics there
        std::vector<float> layerTable = table;
        layerTable[0] = NAN;
        ret = stereo_dibr_render_layer(dibr, &params, table.data(), int(table.size()), &in.picture, &depthMap,
            layerIsBackground ? STEREO_DIBR_LAYER_BACKGROUND : STEREO_DIBR_LAYER_OVERLAY, &second.picture, layerTable.data(), int(layerTable.size()),
            &layerMap, &left.picture, &right.picture);
    }
    stereo_dibr_free(dibr);
    if (ret != 0) {
        return result;
    }
    result.left = fromPlanes(left);
    result.right = fromPlanes(right);
    result.layout = Layout::DepthSeparate;
    return result;
}

bool Picture::isStereo() const { return layout != Layout::None && !left.isNull() && !right.isNull(); }

QSize Picture::oneViewSize() const { return shownSize(isStereo() ? left : original); }

Picture::ViewSize viewSizeFor(const QString &path, const Picture::Options &options)
{
    using Layout = Picture::Layout;
    if (options.view == Picture::View::Mono || options.anaglyph != Picture::AnaglyphColorPair::None
        || (options.inputLayout != Layout::SideBySide && options.inputLayout != Layout::TopAndBottom)) {
        return Picture::ViewSize::Unknown;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return Picture::ViewSize::Unknown;
    }
    // the file as load() reads it: its reader, its mark, its format and its frame as shown (row 1318)
    const QByteArray header = markHeader(file);
    const QByteArray extension = QFileInfo(path).suffix().toLatin1().toLower();
    QImageReader reader(&file,
        extension == "mpo"             ? extension
            : hasJpsDescriptor(header) ? QByteArray("jps")
            : extension == "jps"       ? extension
                                       : QByteArray());
    QString metadata = reader.text(QStringLiteral("Stereo3DLayout"));
    const QByteArray detectedFormat = reader.format();
    const QByteArray format = extension == "jps" || extension == "mpo" || extension == "pns" ? extension : detectedFormat;
    if (detectedFormat == "jxl" && metadata.isEmpty()) {
        metadata = jxlFileLayout(path, presentedSize(reader));
    }
    const int imageCount = reader.imageCount();
    const QSize size = presentedSize(reader);
    if (metadata.isEmpty() && detectedFormat == "png") {
        // a PNG's sTER, from its chunks (Qt's reader gives it only with the picture): no decode
        if (pngStereoChunk(header)) {
            return Picture::ViewSize::Unknown;
        }
    } else if (metadata.isEmpty() && detectedFormat != "jpeg") {
        // another reader that may give the mark only with the picture (a JPEG's marks are in its header: JPS, MPF)
        const QImage image = reader.read();
        if (image.isNull()) {
            return Picture::ViewSize::Unknown;
        }
        metadata = image.text(QStringLiteral("Stereo3DLayout"));
    }
    const Decision decision = decide(metadata, format, header, hasSecondImage(imageCount, format, metadata), options, true);
    if (!decision.unmarked || !size.isValid()) {
        return Picture::ViewSize::Unknown;
    }
    int views = STEREO_POLICY_VIEWS_GUESSED;
    stereo_policy_file_views(QFile::encodeName(path).constData(), &views);
    if (views == STEREO_POLICY_VIEWS_HALF || views == STEREO_POLICY_VIEWS_FULL) {
        return views == STEREO_POLICY_VIEWS_FULL ? Picture::ViewSize::Full : Picture::ViewSize::Half;
    }
    return stereo_policy_video_views_by_shape(size.width(), size.height(), int(options.inputLayout)) == 1 ? Picture::ViewSize::Full
                                                                                                         : Picture::ViewSize::Half;
}

Picture::ViewSize Picture::fileViewSize(const QString &path) { return viewSizeFor(path, fileChoice(path)); }

bool Picture::unmarkedInPairShape(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    // the size as shown first (after the file's own orientation, row 1318), which settles most pictures (a photograph's
    // shape is no pair's) before anything else is read; a HEIF's from its boxes, since its reader decodes to say it
    const QByteArray extension = QFileInfo(path).suffix().toLatin1().toLower();
    if (const QSize boxed = heifShownSize(file); boxed.isValid()) {
        if (!pairByShape(boxed)) {
            return false;
        }
        // and nothing in the file but that picture: no mark, no second view, no depth, which the reader would say after
        // a decode of the whole picture (seconds for a large one, on a file manager's own thread)
        if (extension != "mpo" && extension != "jps" && extension != "pns" && heifPictureAlone(file)) {
            return true;
        }
    }
    QImageReader plain(&file);
    const QSize size = presentedSize(plain);
    if (!size.isValid() || !pairByShape(size)) {
        return false;
    }
    // then the file as load() reads it: its reader, its mark (a PNG's sTER from all its chunks before the picture data, a
    // JPEG XL's from its boxes), its format and a second picture, with no choice of the person's: the question is what
    // the file says of itself
    const QByteArray header = markHeader(file);
    if (extension == "mpo" || extension == "jps" || hasJpsDescriptor(header)) {
        return false;
    }
    QString metadata = plain.text(QStringLiteral("Stereo3DLayout"));
    const QByteArray detectedFormat = plain.format();
    const QByteArray format = extension == "pns" ? extension : detectedFormat;
    if (metadata.isEmpty() && detectedFormat == "jxl") {
        metadata = jxlFileLayout(path, presentedSize(plain));
    }
    if (metadata.isEmpty() && detectedFormat == "png" && pngStereoChunk(header)) {
        return false;
    }
    const Decision decision = decide(metadata, format, header, hasSecondImage(plain.imageCount(), format, metadata), {});
    return decision.unmarked && decision.pixels && !decision.panorama;
}

bool Picture::setFileViewSize(const QString &path, ViewSize size, QString *error)
{
    const QByteArray name = QFile::encodeName(path);
    const int views = size == ViewSize::Half ? STEREO_POLICY_VIEWS_HALF : size == ViewSize::Full ? STEREO_POLICY_VIEWS_FULL : STEREO_POLICY_VIEWS_GUESSED;
    if (stereo_policy_set_file_views(name.constData(), views) != 0) {
        const int code = errno;
        if (error) {
            *error = notKept(name, code);
        }
        return false;
    }
    dropThumbnails(path);
    return true;
}

QImage Picture::sideBySide() const
{
    const bool alpha = left.hasAlphaChannel() || right.hasAlphaChannel();
    return sideBySide(alpha ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
}

QImage Picture::sideBySide(QImage::Format format) const
{
    if (!isStereo()) {
        return {};
    }
    QImage image(left.width() + right.width(), qMax(left.height(), right.height()), format);
    if (image.isNull()) {
        return {};
    }
    image.fill(Qt::transparent);
    if (format == QImage::Format_RGBA64_Premultiplied || format == QImage::Format_RGBX64) {
        if (left.colorSpace() == right.colorSpace()) {
            image.setColorSpace(left.colorSpace());
        }
        // The compositor consumes these exact 16-bit premultiplied samples.
        const auto place = [&](const QImage &view, int x) {
            const QImage converted = view.convertToFormat(format);
            for (int row = 0; row < converted.height(); ++row) {
                std::memcpy(image.scanLine(row) + x * sizeof(QRgba64), converted.constScanLine(row), converted.width() * sizeof(QRgba64));
            }
        };
        place(left, 0);
        place(right, left.width());
    } else {
        QPainter painter(&image);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.drawImage(0, 0, left);
        painter.drawImage(left.width(), 0, right);
    }
    image.setText(QStringLiteral("Stereo3DLayout"), QStringLiteral("sideBySideLeftFirst"));
    return image;
}

Picture Picture::swapped() const
{
    Picture result = *this;
    std::swap(result.left, result.right);
    result.eyeOrder = eyeOrder == EyeOrder::LeftFirst ? EyeOrder::RightFirst : EyeOrder::LeftFirst;
    return result;
}

QString Picture::colorDisclaimer()
{
    return QObject::tr(
        "Colour is reconstructed and approximate: an anaglyph keeps only some of each eye's colour. The original file is never changed.");
}
}
