// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// What the halves' question (row 1311) never touches, through the layer's public API only, so that it also runs on a
// layer that asks it of every file: a file the person keeps one eye of, and a .pns, are pairs even where their halves are
// two pictures, no halves line is written for them and the line that says the halves are not asked is; a file with only
// a kept swap (in the store, or in the older swap attribute) is what it is without it, its eyes swapped (row 1316); a
// picture that cannot be decoded whole gets no
// picture from load(), with a warning and a sentence that names its size, damage, or both where the file does not settle it, and its thumbnail is judged from a second, scaled decode (row 1316);
// an unmarked picture turned by its file's orientation (EXIF, JPEG XL) is judged as it is shown, on every route, its eyes
// the halves of the picture as shown (row 1318); a drawing on a transparent background is flat in each of the twelve inks
// of inkOnTransparency_data() (row 1316); which files a file manager offers the per-file input menu for by their shape (row 1316); and a mark that lies
// past the file's first MiB is read (row 1316). The picture whose halves are two pictures is the sample of the first
// guide drawing (twopictures/, figure 0.337).

#include "picture.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QLoggingCategory>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTransform>
#include <algorithm>

#include <zlib.h>

using Stereo::Picture;
using OutputMode = Stereo::OutputMode;

namespace
{
QStringList messages;
QtMessageHandler shown = nullptr;
// keeps the layer's lines for the counts below, and hands every line on to Qt's handler, so the test's output shows them
void keep(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (QLatin1String(context.category) == QLatin1String("org.sparky.stereo.picture")) {
        messages << message;
    }
    if (shown) {
        shown(type, context, message);
    }
}

// the lines that carry the halves' figure: written only where the halves were compared
int halvesLines()
{
    int count = 0;
    for (const QString &line : std::as_const(messages)) {
        count += line.contains(QLatin1String("(flat from")) ? 1 : 0;
    }
    return count;
}

// the lines that say a kept choice or the .pns name spared the halves: one per decision of such a file
int notAskedLines()
{
    int count = 0;
    for (const QString &line : std::as_const(messages)) {
        count += line.contains(QLatin1String("the halves are not asked")) ? 1 : 0;
    }
    return count;
}

bool said(const QString &words)
{
    for (const QString &line : std::as_const(messages)) {
        if (line.contains(words)) {
            return true;
        }
    }
    return false;
}

// a drawing in one ink on a transparent background: the guide drawing's darkness as the ink's opacity (white paper fully
// transparent), the ink black or white, and what is stored under the transparent pixels the drawing's own white
QImage inkOnClear(const QColor &ink)
{
    const QImage drawing = QImage(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png")).convertToFormat(QImage::Format_RGB32);
    QImage clear(drawing.size(), QImage::Format_ARGB32);
    for (int y = 0; y < drawing.height(); ++y) {
        const QRgb *in = reinterpret_cast<const QRgb *>(drawing.constScanLine(y));
        QRgb *out = reinterpret_cast<QRgb *>(clear.scanLine(y));
        for (int x = 0; x < drawing.width(); ++x) {
            const int alpha = 255 - qGray(in[x]);
            out[x] = alpha == 0 ? qRgba(255, 255, 255, 0) : qRgba(ink.red(), ink.green(), ink.blue(), alpha);
        }
    }
    return clear;
}

// a Krita or an OpenRaster file: a zip whose first entry, not compressed, is the file's type, and the merged picture as PNG
bool writeLayered(const QString &path, const QByteArray &format, const QImage &picture)
{
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !picture.save(&buffer, "PNG")) {
        return false;
    }
    const auto number = [](quint32 value, int bytes) {
        QByteArray out;
        for (int k = 0; k < bytes; ++k) {
            out += char(value >> (8 * k));
        }
        return out;
    };
    const QList<std::pair<QByteArray, QByteArray>> entries{{"mimetype", format == "kra" ? "application/x-krita" : "image/openraster"}, {"mergedimage.png", png}};
    QByteArray zip, directory;
    for (const auto &[name, body] : entries) {
        const QByteArray common = number(10, 2) + number(0, 8) + number(quint32(crc32(0, reinterpret_cast<const Bytef *>(body.constData()), uInt(body.size()))), 4)
            + number(quint32(body.size()), 4) + number(quint32(body.size()), 4) + number(quint32(name.size()), 2) + number(0, 2);
        directory += "PK\1\2" + number(20, 2) + common + number(0, 10) + number(quint32(zip.size()), 4) + name;
        zip += "PK\3\4" + common + name + body;
    }
    const QByteArray end = "PK\5\6" + number(0, 4) + number(2, 2) + number(2, 2) + number(quint32(directory.size()), 4) + number(quint32(zip.size()), 4) + number(0, 2);
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(zip + directory + end) == zip.size() + directory.size() + end.size();
}

// the sentence that is true of a picture too large and of a damaged one, with the picture's size where its file says it
QString eitherWay(const QSize &size)
{
    return (size.isValid() ? QStringLiteral("The picture, %1 by %2 pixels, could not be read: ").arg(size.width()).arg(size.height()) : QStringLiteral("The picture could not be read: "))
        + QStringLiteral("it may be larger than this program can read, or the file may be damaged. If a picture editor opens the file, save a smaller copy there and use the copy.");
}

// A good picture whose reader says another size than it takes, or none (row 1366): the kind by the file's name
bool writeSizeSaidOtherwise(const QString &path, const QSize &size)
{
    const QString name = QFileInfo(path).fileName(), stored = QStringLiteral(UNSETTLED_DIR "/") + name;
    if (QFile::exists(stored)) {
        return (!QFile::exists(path) || QFile::remove(path)) && QFile::copy(stored, path) && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    }
    QImage picture(size, QImage::Format_RGB32);
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            picture.setPixel(x, y, qRgb(x % 256, y % 256, (x * 7 + y * 13) % 256));
        }
    }
    const auto le = [](quint32 value, int count) {
        QByteArray bytes;
        for (int k = 0; k < count; ++k) {
            bytes += char(value >> (8 * k));
        }
        return bytes;
    };
    const auto be = [&le](quint32 value) {
        QByteArray bytes = le(value, 4);
        std::reverse(bytes.begin(), bytes.end());
        return bytes;
    };
    const QString suffix = QFileInfo(path).suffix();
    QByteArray bytes;
    if (suffix == QLatin1String("gif")) { // the tests' other GIF, its screen without a size and its frame of this one
        QFile gif(QStringLiteral(UNSETTLED_DIR "/picture.gif"));
        if (!gif.open(QIODevice::ReadOnly)) {
            return false;
        }
        bytes = gif.readAll();
        const qsizetype frame = 6 + 7 + 3 * 256;
        if (bytes.size() < frame + 10 || bytes[frame] != ',') {
            return false;
        }
        bytes.replace(6, 4, le(0, 4)).replace(frame + 5, 4, QByteArray(le(size.width(), 2) + le(size.height(), 2)));
    } else {
        const bool icon = suffix == QLatin1String("ico") || suffix == QLatin1String("cur"), apart = suffix == QLatin1String("jp2") || suffix == QLatin1String("j2k");
        QBuffer buffer(&bytes);
        const bool lossless = name.startsWith(QLatin1String("lossless")); // Qt's WebP writer at quality 100: a 'VP8L' chunk
        if (!picture.save(&buffer, icon ? "png" : apart ? qPrintable(suffix) : suffix == QLatin1String("webp") ? "webp" : "xbm", lossless ? 100 : -1)
            || (lossless && bytes.mid(12, 4) != "VP8L")) {
            return false;
        }
        buffer.close();
        if (icon) { // one entry, of 256x256, the most a directory can say, and 32 bits, the PNG after it
            bytes.prepend(le(0, 2) + le(suffix == QLatin1String("ico") ? 1 : 2, 2) + le(1, 2) + le(0, 4) + le(1, 2) + le(32, 2) + le(quint32(bytes.size()), 4) + le(22, 4));
        } else if (apart) { // SIZ (ISO/IEC 15444-1, A.5.1): the grid twice as fine, XRsiz and YRsiz 2 for every component
            const qsizetype siz = bytes.indexOf("\xff\x4f\xff\x51") + 4;
            const QByteArray grid = be(size.width() * 2) + be(size.height() * 2);
            if (siz < 4 || bytes.mid(siz + 4, 8) != be(size.width()) + be(size.height())) {
                return false;
            }
            bytes.replace(siz + 4, 32, QByteArray(grid + be(0) + be(0) + grid + be(0) + be(0)));
            for (int component = 0; component < uchar(bytes[siz + 37]); ++component) {
                bytes[siz + 38 + 3 * component + 1] = bytes[siz + 38 + 3 * component + 2] = 2;
            }
            const qsizetype ihdr = bytes.indexOf("ihdr");
            if (ihdr > 0) {
                bytes.replace(ihdr + 4, 8, QByteArray(be(size.height() * 2) + be(size.width() * 2)));
            }
        }
    }
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// the orientations that turn a picture a quarter (EXIF and JPEG XL 5 to 8) as Qt's readers name them (Qt's JPEG reader:
// 5 transposes, which Qt calls a flip then a quarter turn; 7 transverses, a mirror then a quarter turn)
QImageIOHandler::Transformations orientationTurn(int orientation)
{
    switch (orientation) {
    case 5:
        return QImageIOHandler::TransformationFlipAndRotate90;
    case 6:
        return QImageIOHandler::TransformationRotate90;
    case 7:
        return QImageIOHandler::TransformationMirrorAndRotate90;
    default:
        return QImageIOHandler::TransformationRotate270;
    }
}

QImage twoPictures()
{
    return QImage(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png")).convertToFormat(QImage::Format_RGB32);
}

QImage realPair()
{
    return QImage(QStringLiteral(TWOPICTURES_DIR "/samples/473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-side-by-side-3840x1080.png"))
        .convertToFormat(QImage::Format_RGB32);
}

// an EXIF block with one orientation value (TIFF 6.0 tag 274; 6: turned 90 degrees clockwise to be shown)
QByteArray exifOrientation(quint16 value)
{
    QByteArray tiff("MM\0*\0\0\0\x08", 8);
    const auto u16 = [&tiff](quint16 v) {
        tiff.append(char(v >> 8)).append(char(v & 0xff));
    };
    const auto u32 = [&tiff](quint32 v) {
        for (int s = 24; s >= 0; s -= 8) {
            tiff.append(char((v >> s) & 0xff));
        }
    };
    u16(1);
    u16(0x0112);
    u16(3);
    u32(1);
    u16(value);
    u16(0);
    u32(0);
    const QByteArray app1 = QByteArray("Exif\0\0", 6) + tiff;
    QByteArray segment("\xff\xe1", 2);
    segment.append(char((app1.size() + 2) >> 8)).append(char((app1.size() + 2) & 0xff));
    return segment + app1;
}

// a PNG chunk with its length and CRC (PNG third edition 5.3)
QByteArray pngChunk(const QByteArray &type, const QByteArray &data)
{
    QByteArray chunk;
    const auto u32 = [&chunk](quint32 v) {
        for (int s = 24; s >= 0; s -= 8) {
            chunk.append(char((v >> s) & 0xff));
        }
    };
    u32(quint32(data.size()));
    const QByteArray body = type + data;
    chunk += body;
    u32(quint32(crc32(0, reinterpret_cast<const Bytef *>(body.constData()), uInt(body.size()))));
    return chunk;
}

// count APP2 segments of 64 KiB that are no one's mark, the most a marker segment holds (ITU-T T.81 B.1.1.4)
QByteArray jpegFiller(int count)
{
    QByteArray segments;
    for (int i = 0; i < count; ++i) {
        QByteArray segment("\xff\xe2\xff\xff", 4);
        segment += QByteArray("FILLER", 6) + QByteArray(65533 - 6, 'x');
        segments += segment;
    }
    return segments;
}

// the picture a viewer shows: the file read with its orientation applied, as Qt's reader applies it when asked
QImage shownPicture(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    return reader.read().convertToFormat(QImage::Format_RGB32);
}

// a JPEG of stored with its EXIF orientation
bool writeTurnedJpeg(const QString &path, const QImage &stored, int orientation)
{
    QByteArray jpeg;
    {
        QBuffer buffer(&jpeg);
        if (!buffer.open(QIODevice::WriteOnly) || !stored.save(&buffer, "JPEG", 90)) {
            return false;
        }
    }
    jpeg.insert(2, exifOrientation(quint16(orientation)));
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(jpeg) == jpeg.size();
}

// the eyes of a pair are the halves of the picture as shown
bool eyesAsShown(const Picture &picture, const QImage &shown)
{
    const int half = shown.width() / 2;
    return picture.isStereo() && picture.left.convertToFormat(QImage::Format_RGB32) == shown.copy(0, 0, half, shown.height())
        && picture.right.convertToFormat(QImage::Format_RGB32) == shown.copy(half, 0, shown.width() - half, shown.height());
}
}

class UnmarkedChoiceTest : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
    QString write(const QString &name, const QImage &image, const char *format = "PNG")
    {
        const QString path = dir.filePath(name);
        if (!image.save(path, format, 90)) {
            return {};
        }
        return path;
    }
private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(dir.isValid());
        qputenv("XDG_STATE_HOME", QFile::encodeName(dir.filePath(QStringLiteral("state"))));
        QLoggingCategory::setFilterRules(QStringLiteral("org.sparky.stereo.picture.debug=true"));
        shown = qInstallMessageHandler(keep);
        QVERIFY(!twoPictures().isNull());
    }

    // the control: the same picture with no choice is flat, by its halves, with its line
    void control()
    {
        const QString path = write(QStringLiteral("control.png"), twoPictures());
        messages.clear();
        QVERIFY(!Picture::load(path, {}, OutputMode::Stereo).isStereo());
        QVERIFY(!Picture::loadPair(path, QSize(256, 256), {}).isStereo());
        QCOMPARE(halvesLines(), 2);
    }

    // A kept "Swap left and right eyes" alone does not say what the file is (row 1316): its packing is decided exactly as with
    // no choice, then the eyes are swapped, in the store or in the older swap attribute (user.stereo-policy.swap-eyes),
    // for the viewer and the thumbnail. A drawing stays flat, a real pair stays a pair with its eyes swapped, the three
    // pairs the colour test alone takes for red and cyan (row 1314) stay pairs, a red-cyan picture stays what it was, and
    // a .pns stays the pair its name says.
    void keptSwap_data()
    {
        QTest::addColumn<QString>("sample");
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("attribute");
        const QString drawing = QStringLiteral("guide-drawing-01-workflow-six-steps-white");
        QTest::newRow("a flat drawing") << drawing << QStringLiteral("s-drawing.png") << false;
        QTest::newRow("a flat drawing, the older attribute") << drawing << QStringLiteral("s-drawing-a.png") << true;
        QTest::newRow("a real pair") << QStringLiteral("473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-side-by-side-3840x1080") << QStringLiteral("s-pair.png") << false;
        QTest::newRow("a real pair, the older attribute")
            << QStringLiteral("473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-side-by-side-3840x1080") << QStringLiteral("s-pair-a.png") << true;
        QTest::newRow("pov-popped-objects-in-front") << QStringLiteral("pov-popped-objects-in-front-3840x1080") << QStringLiteral("s-popped.png") << false;
        QTest::newRow("pov-moved-between-shots") << QStringLiteral("pov-moved-between-shots-2880x1080") << QStringLiteral("s-moved.png") << false;
        QTest::newRow("pov-vertical-misaligned-3px") << QStringLiteral("pov-vertical-misaligned-3px-2880x1080") << QStringLiteral("s-vertical.png") << false;
        QTest::newRow("a red-cyan picture in the band") << QStringLiteral("made-colour-473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-3840x1080-1920x800")
                                                        << QStringLiteral("s-red-cyan.png") << false;
        QTest::newRow("a red-cyan picture whose halves are two") << QStringLiteral("made-colour-SparkyStereoMarbleAtlantic-7680x2160-1920x800")
                                                                 << QStringLiteral("s-red-cyan-flat.png") << false;
        QTest::newRow("a drawing named .pns") << drawing << QStringLiteral("s-named.pns") << false;
    }
    void keptSwap()
    {
        QFETCH(QString, sample);
        QFETCH(QString, name);
        QFETCH(bool, attribute);
        const QImage image = QImage(QStringLiteral(TWOPICTURES_DIR "/samples/") + sample + QStringLiteral(".png")).convertToFormat(QImage::Format_RGB32);
        QVERIFY(!image.isNull());
        const QString path = write(name, image);
        const Picture before = Picture::load(path, {}, OutputMode::Stereo);
        const bool smallBefore = Picture::loadPair(path, QSize(256, 256), {}).isStereo();
        if (attribute) {
            if (!Picture::setUserSwapEyes(path, true)) {
                QSKIP("the file system here keeps no extended attributes");
            }
            QVERIFY(Picture::userSwapEyes(path));
        } else {
            Picture::Options swap;
            swap.swapEyes = true;
            QVERIFY(Picture::setFileChoice(path, swap));
        }
        const Picture after = Picture::load(path, {}, OutputMode::Stereo);
        QCOMPARE(after.isStereo(), before.isStereo());
        QCOMPARE(after.anaglyph, before.anaglyph);
        QCOMPARE(after.source, before.source);
        QCOMPARE(Picture::loadPair(path, QSize(256, 256), {}).isStereo(), smallBefore);
        QCOMPARE(after.left, before.right);
        QCOMPARE(after.right, before.left);
        if (name.contains(QLatin1String("popped")) || name.contains(QLatin1String("moved")) || name.contains(QLatin1String("vertical"))
            || name.contains(QLatin1String("s-pair")) || name.endsWith(QLatin1String(".pns"))) {
            QVERIFY2(after.isStereo() && after.anaglyph == Picture::AnaglyphColorPair::None, "a pair with a kept swap is not shown as a pair");
        }
        if (name.contains(QLatin1String("s-drawing"))) {
            QVERIFY2(!after.isStereo(), "a flat drawing with a kept swap is cut in two");
        }
        QVERIFY(Picture::setFileChoice(path, {}));
    }

    // a stored one-eye view: the chosen eye, not the whole picture
    void keptEye()
    {
        const QImage image = twoPictures();
        const QString path = write(QStringLiteral("left-eye.png"), image);
        Picture::Options eye;
        eye.view = Picture::View::LeftOnly;
        QVERIFY(Picture::setFileChoice(path, eye));
        messages.clear();
        const Picture shown = Picture::load(path, {}, OutputMode::Stereo);
        QCOMPARE(shown.original.size(), QSize(image.width() / 2, image.height()));
        QCOMPARE(shown.original.convertToFormat(QImage::Format_RGB32), image.copy(0, 0, image.width() / 2, image.height()));
        QCOMPARE(halvesLines(), 0);
        QCOMPARE(notAskedLines(), 1);
    }

    // a stored right-eye view: the right half, not the whole picture
    void keptRightEye()
    {
        const QImage image = twoPictures();
        const QString path = write(QStringLiteral("right-eye.png"), image);
        Picture::Options eye;
        eye.view = Picture::View::RightOnly;
        QVERIFY(Picture::setFileChoice(path, eye));
        messages.clear();
        const Picture shown = Picture::load(path, {}, OutputMode::Stereo);
        QCOMPARE(shown.original.size(), QSize(image.width() / 2, image.height()));
        QCOMPARE(shown.original.convertToFormat(QImage::Format_RGB32), image.copy(image.width() / 2, 0, image.width() / 2, image.height()));
        QCOMPARE(halvesLines(), 0);
        QCOMPARE(notAskedLines(), 1);
    }

    // a .pns name without sTER: a pair by its name
    void pnsName()
    {
        const QString path = write(QStringLiteral("named.pns"), twoPictures());
        messages.clear();
        const Picture shown = Picture::load(path, {}, OutputMode::Stereo);
        QVERIFY2(shown.isStereo(), "a .pns is flat");
        QCOMPARE(shown.source, Picture::Source::Shape);
        QVERIFY2(Picture::loadPair(path, QSize(256, 256), {}).isStereo(), "its thumbnail is flat");
        QCOMPARE(halvesLines(), 0);
        QCOMPARE(notAskedLines(), 2);
    }

    // The whole picture cannot be decoded (Qt's allocation limit, as QT_IMAGEIO_MAXALLOC sets it). The viewer's route gets
    // no picture, as before row 1316, and a warning in the layer's category says why, also where debug lines are off (as
    // Debian's qtlogging.ini sets them): a reduced picture handed over as the picture would be a silent substitute (row
    // 1316). The thumbnail's route, asked for a small picture, reads it again scaled by JPEG's handler with its halves as
    // wide as the sample and compares them from that: the drawing is flat and the real pair a pair, as decoded whole.
    void notDecodedWhole_data()
    {
        QTest::addColumn<bool>("drawing");
        QTest::newRow("a drawing, two pictures") << true;
        QTest::newRow("a real pair") << false;
    }
    void notDecodedWhole()
    {
        QFETCH(bool, drawing);
        const QImage big = (drawing ? twoPictures() : realPair()).scaled(2400, 750, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QString path = write(drawing ? QStringLiteral("big-drawing.jpg") : QStringLiteral("big-pair.jpg"), big, "JPEG");
        QVERIFY(!path.isEmpty());
        const int limit = QImageReader::allocationLimit();
        QImageReader::setAllocationLimit(1);
        QLoggingCategory::setFilterRules(QStringLiteral("*.debug=false"));
        messages.clear();
        const Picture viewer = Picture::load(path, {}, OutputMode::Stereo);
        const QStringList warned = messages;
        QLoggingCategory::setFilterRules(QStringLiteral("org.sparky.stereo.picture.debug=true"));
        messages.clear();
        const Picture thumbnail = Picture::loadPair(path, QSize(128, 128), {});
        QImageReader::setAllocationLimit(limit);
        const QString lines = messages.join(QLatin1Char('\n'));
        QVERIFY2(viewer.original.isNull() && !viewer.isStereo(), "the viewer's route got a reduced picture");
        QVERIFY2(warned.size() == 1 && warned.first().contains(QStringLiteral("could not be decoded"))
                     && warned.first().contains(QStringLiteral("2400x750 pixels")) && warned.first().contains(QStringLiteral("allocation limit")),
            qPrintable(warned.join(QLatin1Char('\n'))));
        QCOMPARE(thumbnail.isStereo(), !drawing);
        QCOMPARE(halvesLines(), 1);
        QVERIFY2(said(QStringLiteral("QSize(2400, 750)")) && said(QStringLiteral("the sample is from a second decode at 512x160: the whole picture could not be decoded: ")),
            qPrintable(lines));
        // decoded whole, the same file gets the same verdict on both routes
        QCOMPARE(Picture::loadPair(path, QSize(128, 128), {}).isStereo(), !drawing);
        QCOMPARE(Picture::load(path, {}, OutputMode::Stereo).isStereo(), !drawing);
    }

    // A thumbnail that gets no picture says why in the same words and the same category, as a warning, also where debug lines
    // are off (row 1316): a file that cannot be opened, and one that cannot be decoded, scaled or whole.
    void thumbnailSaysWhy()
    {
        const QString broken = dir.filePath(QStringLiteral("broken.png"));
        {
            QFile file(broken);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("no picture") > 0);
        }
        const QString absent = dir.filePath(QStringLiteral("absent-thumbnail.png"));
        QLoggingCategory::setFilterRules(QStringLiteral("*.debug=false"));
        messages.clear();
        QVERIFY(!Picture::loadPair(broken, QSize(256, 256), {}).isStereo());
        const QStringList undecoded = messages;
        messages.clear();
        QVERIFY(!Picture::loadPair(absent, QSize(256, 256), {}).isStereo());
        const QStringList unopened = messages;
        QLoggingCategory::setFilterRules(QStringLiteral("org.sparky.stereo.picture.debug=true"));
        QVERIFY2(undecoded.size() == 1 && undecoded.first().startsWith(broken + QStringLiteral(" could not be decoded: ")), qPrintable(undecoded.join(QLatin1Char('\n'))));
        QVERIFY2(unopened.size() == 1 && unopened.first().startsWith(absent + QStringLiteral(" could not be opened: ")), qPrintable(unopened.join(QLatin1Char('\n'))));
    }

    // API 1.26.3 begins
    // loadPair()'s overload hands the person's sentence to a program, and nothing where the file was judged, a pair or flat
    void thumbnailHandsOnWhy()
    {
        const QString broken = dir.filePath(QStringLiteral("broken-too.png"));
        {
            QFile file(broken);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("no picture") > 0);
        }
        QString problem;
        QVERIFY(!Picture::loadPair(broken, QSize(256, 256), {}, &problem).isStereo());
        QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be read: ")) && !problem.contains(QStringLiteral("broken-too")), qPrintable(problem));
        QVERIFY(!Picture::loadPair(write(QStringLiteral("judged.png"), twoPictures()), QSize(256, 256), {}, &problem).isStereo());
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    // appliedOrientation() is the turn load() applies, for a program that turns pictures itself (KPhotoAlbum): turning the
    // stored picture by it gives what load() hands over, and it is none where load() hands the picture over as stored (a
    // marked file, an upright one).
    void appliedOrientation_data()
    {
        QTest::addColumn<int>("orientation");
        QTest::addColumn<bool>("marked");
        for (int orientation = 1; orientation <= 8; ++orientation) {
            QTest::addRow("orientation %d", orientation) << orientation << false;
            QTest::addRow("orientation %d, marked", orientation) << orientation << true;
        }
    }
    void appliedOrientation()
    {
        QFETCH(int, orientation);
        QFETCH(bool, marked);
        const QImage photo = realPair().copy(0, 0, 192, 144);
        const QString path = dir.filePath(QStringLiteral("applied-%1.%2").arg(orientation).arg(marked ? QStringLiteral("jps") : QStringLiteral("jpg")));
        QVERIFY(writeTurnedJpeg(path, photo, orientation));
        // the file's own orientation, as Qt's JPEG reader names it (the JPS reader reports none)
        const QImageIOHandler::Transformations own = QImageReader(path, "jpeg").transformation();
        QCOMPARE(own == QImageIOHandler::TransformationNone, orientation == 1);
        QCOMPARE(Picture::appliedOrientation(path), marked ? QImageIOHandler::Transformations(QImageIOHandler::TransformationNone) : own);
        const Picture picture = Picture::load(path, {}, OutputMode::Stereo);
        QCOMPARE(picture.original.size(), !marked && orientation >= 5 ? photo.size().transposed() : photo.size());
    }
    // API 1.26.3 ends

    // load()'s overload that says why there is no picture (row 1316): a sentence for the person beside the warning, empty with a picture
    void notDecodedWholeSaid()
    {
        const QImage big = twoPictures().scaled(2400, 750, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QString path = write(QStringLiteral("big-said.jpg"), big, "JPEG");
        const int limit = QImageReader::allocationLimit();
        QImageReader::setAllocationLimit(1);
        QString problem;
        const Picture viewer = Picture::load(path, {}, OutputMode::Stereo, &problem);
        QImageReader::setAllocationLimit(limit);
        QVERIFY(viewer.original.isNull());
        // the person's sentence: the size, what to do, and neither the file's path nor Qt's words (those are the log's)
        QVERIFY2(problem.contains(QStringLiteral("2400 by 750 pixels")) && problem.contains(QStringLiteral("Save a smaller copy"))
                     && !problem.contains(QLatin1Char('/')) && !problem.contains(QStringLiteral("limit")),
            qPrintable(problem));
        QVERIFY(!Picture::load(path, {}, {}, Picture::DepthPicture::Shown, OutputMode::Stereo, &problem).original.isNull());
        QVERIFY(problem.isEmpty());
        // a file that cannot be opened is said too
        const QString absent = path + QStringLiteral(".absent");
        QVERIFY(Picture::load(absent, {}, OutputMode::Stereo, &problem).original.isNull());
        QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be opened: ")) && problem.endsWith(QLatin1Char('.')) && !problem.contains(QLatin1Char('/')), qPrintable(problem));
    }

    // A picture that is only too large is told by its size in every format, when it is opened and at the save, and a damaged
    // one as damaged (row 1316, continuation 9). Qt's PNG reader has no size left after its read failed, and a picture of 16
    // bits a channel takes eight bytes a pixel: with four this one would seem to fit. Qt counts at least four bytes a pixel
    // (QImageReader::setAllocationLimit()): at their own depth the grey, palette and one-bit pictures would all seem to fit.
    void tooLargeOrDamaged_data()
    {
        QTest::addColumn<QByteArray>("format");
        QTest::addColumn<QImage::Format>("pixels");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("rest"); // what a damaged copy keeps, in bytes, 0: half, -1: no such copy, -2: half, told as either (nobody states its count)
        QTest::newRow("PNG, 8 bits") << QByteArray("png") << QImage::Format_RGB32 << QSize(1200, 400) << 0;
        QTest::newRow("PNG, 16 bits") << QByteArray("png") << QImage::Format_RGBX64 << QSize(640, 256) << 0;
        QTest::newRow("JPEG") << QByteArray("jpg") << QImage::Format_RGB32 << QSize(1200, 400) << 300;
        QTest::newRow("WebP") << QByteArray("webp") << QImage::Format_RGB32 << QSize(1200, 400) << 0;
        QTest::newRow("TIFF") << QByteArray("tif") << QImage::Format_RGB32 << QSize(1200, 400) << 0;
        QTest::newRow("BMP") << QByteArray("bmp") << QImage::Format_RGB32 << QSize(1200, 400) << 40;
        QTest::newRow("PNG, grey, 8 bits") << QByteArray("png") << QImage::Format_Grayscale8 << QSize(1200, 400) << 0;
        QTest::newRow("PNG, grey, 16 bits") << QByteArray("png") << QImage::Format_Grayscale16 << QSize(1200, 400) << 0;
        QTest::newRow("PNG, palette") << QByteArray("png") << QImage::Format_Indexed8 << QSize(1200, 400) << 0;
        QTest::newRow("PNG, one bit") << QByteArray("png") << QImage::Format_Mono << QSize(1200, 400) << 0;
        QTest::newRow("JPEG, grey") << QByteArray("jpg") << QImage::Format_Grayscale8 << QSize(1200, 400) << 300;
        QTest::newRow("TIFF, grey") << QByteArray("tif") << QImage::Format_Grayscale8 << QSize(1200, 400) << 0;
        // KImageFormats' readers that say no depth, or no size of a picture they refuse: the file's own boxes say them (JPEG
        // 2000's reader counts 32 bits for every component)
        QTest::newRow("AVIF, 16 bits") << QByteArray("avif") << QImage::Format_RGBX64 << QSize(640, 256) << -2;
        QTest::newRow("AVIF, 8 bits") << QByteArray("avif") << QImage::Format_RGB32 << QSize(1200, 400) << -2;
        QTest::newRow("HEIC, 16 bits") << QByteArray("heic") << QImage::Format_RGBX64 << QSize(640, 256) << -2;
        QTest::newRow("HEIC, 8 bits") << QByteArray("heic") << QImage::Format_RGB32 << QSize(1200, 400) << -2;
        QTest::newRow("JPEG XL, 8 bits") << QByteArray("jxl") << QImage::Format_RGB32 << QSize(1200, 400) << -2;
        QTest::newRow("JPEG 2000, colour") << QByteArray("jp2") << QImage::Format_RGB32 << QSize(400, 240) << 0;
        QTest::newRow("XBM, one bit, its reader knows it by a decode") << QByteArray("xbm") << QImage::Format_MonoLSB << QSize(1200, 400) << -1;
        QTest::newRow("JPEG 2000, a bare codestream") << QByteArray("j2k") << QImage::Format_RGB32 << QSize(400, 240) << 0;
    }
    void tooLargeOrDamaged()
    {
        QFETCH(QByteArray, format);
        QFETCH(QImage::Format, pixels);
        QFETCH(QSize, size);
        QFETCH(int, rest);
        QVERIFY2(QImageWriter::supportedImageFormats().contains(format), "the image format plugins (qt6-image-formats-plugins, kimageformat6-plugins) are needed");
        const QString path = dir.filePath(QStringLiteral("large-%1.%2").arg(int(pixels)).arg(QString::fromLatin1(format)));
        QVERIFY(realPair().scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(pixels).save(path));
        QCOMPARE(QImageReader(path).read().depth(), QImage(1, 1, pixels).depth()); // written at this depth
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit, &path] {
            QImageReader::setAllocationLimit(limit);
            Picture::setFileChoice(path, {});
        });
        const QString large = QStringLiteral("The picture, %1 by %2 pixels, is larger than this program can read.").arg(size.width()).arg(size.height());
        QString problem;
        QImageReader::setAllocationLimit(1);
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QVERIFY2(problem.startsWith(large), qPrintable(problem));
        if (format == "png" || format == "jpg") {
            Picture::Options packing;
            packing.inputLayout = Picture::Layout::SideBySide;
            QVERIFY(Picture::setFileChoice(path, packing) && Picture::setFileViewSize(path, Picture::ViewSize::Full));
            const Picture::SaveResult saved = Picture::saveFileChoice(path);
            QVERIFY2(!saved.success && saved.error.startsWith(large), qPrintable(saved.error));
            QVERIFY(Picture::setFileChoice(path, {}));
        }
        QImageReader::setAllocationLimit(limit);
        QVERIFY(!Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        if (rest == -1) { // Qt's XBM reader takes one that is cut short
            return;
        }
        // the same file cut short, within the limit
        QVERIFY(QFile::resize(path, rest > 0 ? rest : QFileInfo(path).size() / 2));
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        if (rest == -2) {
            QCOMPARE(problem, eitherWay(format == "avif" ? QSize() : size)); // the AVIF reader parses the whole file before it says a size
        } else {
            QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be read: ")) && problem.endsWith(QStringLiteral(". The file may be damaged.")), qPrintable(problem));
        }
    }

    // Where nobody states what a reader counts, or its most is more than the limit, one sentence is true either way (row
    // 1316, continuations 11 and 12): a good picture this program cannot take is never told as
    // damaged alone, and a damaged one that fits is never told as too large alone. The same files cut short at the same limit
    // get the same sentence, and a damaged picture whose depth is known and that fits is told as damaged, also where it is
    // more than half the limit (at 32 bits a pixel; a minimum of 64 would call it too large).
    void largerOrDamaged_data()
    {
        QTest::addColumn<QByteArray>("format");
        QTest::addColumn<QImage::Format>("pixels");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("rest"); // what the damaged copy keeps, in bytes, 0: half
        QTest::addColumn<bool>("reads"); // the good file, at a limit of 1 MB
        QTest::addColumn<bool>("either"); // told of the damaged copy
        QTest::newRow("JPEG XL, 16 bits") << QByteArray("jxl") << QImage::Format_RGBX64 << QSize(640, 256) << 0 << false << true;
        QTest::newRow("JPEG XL, floating point") << QByteArray("jxl") << QImage::Format_RGBX32FPx4 << QSize(400, 200) << 0 << false << true;
        QTest::newRow("DDS, floating point") << QByteArray("dds") << QImage::Format_RGBA32FPx4 << QSize(400, 200) << 0 << false << true;
        QTest::newRow("HEIC, 8 bits, under the limit without its library's own planes") << QByteArray("heic") << QImage::Format_RGB32 << QSize(640, 400) << 0 << false << true;
        QTest::newRow("Krita, no size said") << QByteArray("kra") << QImage::Format_RGB32 << QSize(1200, 400) << 0 << false << true;
        QTest::newRow("OpenRaster, no size said") << QByteArray("ora") << QImage::Format_RGB32 << QSize(1200, 400) << 0 << false << true;
        QTest::newRow("PNG") << QByteArray("png") << QImage::Format_RGB32 << QSize(480, 400) << 0 << true << false;
        QTest::newRow("JPEG") << QByteArray("jpg") << QImage::Format_RGB32 << QSize(480, 400) << 300 << true << false;
        QTest::newRow("WebP") << QByteArray("webp") << QImage::Format_RGB32 << QSize(480, 400) << 0 << true << false;
        QTest::newRow("AVIF, 8 bits") << QByteArray("avif") << QImage::Format_RGB32 << QSize(480, 400) << 0 << true << true;
        QTest::newRow("JPEG 2000, grey") << QByteArray("jp2") << QImage::Format_Grayscale8 << QSize(480, 400) << 0 << true << false;
        QTest::newRow("HEIC, 8 bits, small") << QByteArray("heic") << QImage::Format_RGB32 << QSize(320, 200) << 0 << true << true;
    }
    void largerOrDamaged()
    {
        QFETCH(QByteArray, format);
        QFETCH(QImage::Format, pixels);
        QFETCH(QSize, size);
        QFETCH(int, rest);
        QFETCH(bool, reads);
        QFETCH(bool, either);
        const QString path = dir.filePath(QStringLiteral("either-%1.%2").arg(int(pixels)).arg(QString::fromLatin1(format)));
        const QImage picture = realPair().scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(pixels);
        if (format == "kra" || format == "ora") {
            QVERIFY(writeLayered(path, format, picture));
        } else {
            QVERIFY2(QImageWriter::supportedImageFormats().contains(format), "the image format plugins (qt6-image-formats-plugins, kimageformat6-plugins) are needed");
            QVERIFY(picture.save(path));
        }
        QCOMPARE(QImageReader(path).read().size(), size);
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        QImageReader::setAllocationLimit(1);
        const QString said = eitherWay(format == "kra" || format == "ora" ? QSize() : size);
        QString problem;
        QCOMPARE(!Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull(), reads);
        QCOMPARE(problem, reads ? QString() : said);
        QVERIFY(QFile::resize(path, rest ? rest : QFileInfo(path).size() / 2));
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        if (either) {
            QCOMPARE(problem, format == "avif" ? eitherWay(QSize()) : said); // the AVIF reader parses the whole file before it says a size
        } else {
            QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be read: ")) && problem.endsWith(QStringLiteral(" The file may be damaged.")), qPrintable(problem));
        }
    }

    // The HEIF reader names a file by its brand; one with JPEG 2000's brand ("hej2" to Qt) is told by the same boxes
    void largeHeifOfAnotherBrand()
    {
        if (!QImageReader::supportedImageFormats().contains("hej2")) {
            QSKIP("libheif's JPEG 2000 decoder (libheif-plugin-j2kdec) is needed");
        }
        const QString path = dir.filePath(QStringLiteral("brand.heic"));
        QVERIFY(realPair().scaled(1200, 400).save(path));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite) && file.seek(8) && file.write("j2ki") == 4);
        file.close();
        QCOMPARE(QImageReader(path).format(), QByteArray("hej2"));
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        QImageReader::setAllocationLimit(1);
        QString problem;
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QVERIFY2(problem.startsWith(QStringLiteral("The picture, 1200 by 400 pixels, is larger than this program can read.")), qPrintable(problem));
    }

    // A count that was measured is no bound (row 1316, continuation 12): each of these good pictures fits the limit at the size
    // and the depth its file says, and its reader refuses it, since it counts more: planes of full chroma, a layer or a frame
    // larger than the canvas, the picture before its clean aperture. Read without a limit, never told as damaged alone under
    // one; and the same file cut short is told either way too (autotests/unsettled/README.md).
    void countStatedByNobody_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QSize>("size");
        QTest::newRow("HEIC, 4:4:4") << QStringLiteral("heic-chroma-444.heic") << QSize(400, 320);
        QTest::newRow("XCF, a layer larger than the canvas") << QStringLiteral("xcf-layer-larger-than-canvas.xcf") << QSize(320, 200);
        QTest::newRow("AVIF, a clean aperture") << QStringLiteral("avif-clean-aperture.avif") << QSize(320, 200);
        QTest::newRow("JPEG XL, a frame larger than the canvas") << QStringLiteral("jxl-frame-larger-than-canvas.jxl") << QSize(320, 200);
    }
    void countStatedByNobody()
    {
        QFETCH(QString, name);
        QFETCH(QSize, size);
        const QString path = dir.filePath(name);
        QVERIFY(QFile::copy(QStringLiteral(UNSETTLED_DIR "/") + name, path) && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        QString problem;
        QCOMPARE(Picture::load(path, {}, OutputMode::Stereo, &problem).original.size(), size); // a good picture
        QImageReader::setAllocationLimit(1);
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QCOMPARE(problem, eitherWay(size));
        // the log's line says that the count is a least and no most
        QVERIFY2(!messages.isEmpty() && messages.last().contains(QStringLiteral(" pixels, counted at 32 bits a pixel or more; ")), qPrintable(messages.join(QLatin1Char('\n'))));
        QVERIFY(QFile::resize(path, QFileInfo(path).size() * 6 / 10));
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QCOMPARE(problem, eitherWay(name.endsWith(QStringLiteral(".avif")) ? QSize() : size)); // its reader parses the whole file before it says a size
    }

    // A HEIC that does not say its depth ("pixi" is not there) is unsettled like the others: a damaged one that fits is told so
    void heicWithoutItsDepth()
    {
        const QString path = dir.filePath(QStringLiteral("no-pixi.heic"));
        QVERIFY(realPair().scaled(320, 200).save(path));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        const qint64 pixi = file.readAll().indexOf("pixi");
        QVERIFY(pixi > 0 && file.seek(pixi) && file.write("free") == 4);
        file.close();
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        QImageReader::setAllocationLimit(1);
        QString problem;
        QVERIFY2(!Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull(), qPrintable(problem));
        QVERIFY(QFile::resize(path, QFileInfo(path).size() / 2));
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QCOMPARE(problem, eitherWay(QSize(320, 200)));
    }

    // A GIF, a JPS and an MPO hold 8 bits a sample and no more, whatever their reader leaves unsaid: a damaged one that fits
    // is told as damaged alone. A JPS and an MPO lose their quantization tables (each DQT marker becomes a comment): their
    // reader still says a size then, and none of a copy cut before its data, while a copy cut in its data is read as far as it goes
    void eightBitsByTheFormat_data()
    {
        QTest::addColumn<QByteArray>("format");
        QTest::newRow("GIF") << QByteArray("gif");
        QTest::newRow("JPS") << QByteArray("jps");
        QTest::newRow("MPO") << QByteArray("mpo");
    }
    void eightBitsByTheFormat()
    {
        QFETCH(QByteArray, format);
        const QString path = dir.filePath(QStringLiteral("eight.") + QString::fromLatin1(format));
        if (format == "gif") {
            QVERIFY(QFile::copy(QStringLiteral(UNSETTLED_DIR "/picture.gif"), path) && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
        } else {
            QVERIFY(realPair().scaled(480, 400, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(path));
        }
        QCOMPARE(QImageReader(path).format(), format);
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        QImageReader::setAllocationLimit(1);
        QString problem;
        QVERIFY2(!Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull(), qPrintable(problem));
        if (format == "gif") { // cut where the picture's own data begins
            QVERIFY(QFile::resize(path, 6 + 7 + 3 * 256));
        } else {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QByteArray bytes = file.readAll();
            const QSize said = QImageReader(path).size();
            QVERIFY(said.isValid() && bytes.contains("\xff\xdb"));
            bytes.replace("\xff\xdb", "\xff\xfe");
            QVERIFY(file.seek(0) && file.write(bytes) == bytes.size());
            file.close();
            QCOMPARE(QImageReader(path).size(), said);
        }
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be read: ")) && problem.endsWith(QStringLiteral(" The file may be damaged.")), qPrintable(problem));
    }

    // With no limit set a read that failed did not fail for its size: damaged, whether the file says its size (HEIC, XCF) or not
    // (Krita); and a file that no reader knows was refused by none for its size, under a limit too
    void damagedWithoutALimit()
    {
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        const QString heic = dir.filePath(QStringLiteral("no-limit.heic")), xcf = dir.filePath(QStringLiteral("no-limit.xcf")), krita = dir.filePath(QStringLiteral("no-limit.kra")),
                      text = dir.filePath(QStringLiteral("no-picture.txt"));
        QVERIFY(realPair().scaled(480, 200).save(heic) && writeLayered(krita, "kra", realPair().scaled(480, 200)));
        QVERIFY(QFile::copy(QStringLiteral(UNSETTLED_DIR "/xcf-layer-larger-than-canvas.xcf"), xcf) && QFile::setPermissions(xcf, QFile::ReadOwner | QFile::WriteOwner));
        QFile none(text);
        QVERIFY(none.open(QIODevice::WriteOnly) && none.write("no picture at all") > 0);
        none.close();
        QString problem;
        for (const QString &path : {heic, xcf, krita}) {
            QVERIFY(QFile::resize(path, QFileInfo(path).size() / 2));
            QImageReader::setAllocationLimit(0);
            QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
            QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be read: ")) && problem.endsWith(QStringLiteral(" The file may be damaged.")), qPrintable(path + problem));
            QImageReader::setAllocationLimit(limit);
            QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
            QCOMPARE(problem, eitherWay(path == heic ? QSize(480, 200) : path == xcf ? QSize(320, 200) : QSize()));
        }
        QVERIFY(Picture::load(text, {}, OutputMode::Stereo, &problem).original.isNull());
        QVERIFY2(problem.endsWith(QStringLiteral(" The file may be damaged.")), qPrintable(problem));
    }

    // The size a reader says is not always the one it takes (row 1366): an animated WebP over the limit has none said, an ICO and
    // a CUR say the entry of their directory and take the PNG in it whole, a GIF says its first frame and takes its screen, an XBM
    // is known by a decode alone, and the grid of a JPEG 2000 may be finer than its samples. A good one is told by the size taken,
    // or either way where the file does not say it in its first bytes; one damaged that fits is not told as too large, and with no
    // limit set never either way.
    void sizeSaidIsNotTheOneTaken_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("small"); // the limits in MB, the good file is refused at one and read at the other
        QTest::addColumn<int>("enough");
        QTest::addColumn<bool>("said"); // by the size
        QTest::addColumn<int>("rest"); // what the damaged copy keeps, in bytes, 0: half
        QTest::addColumn<bool>("either"); // told of the damaged copy
        QTest::newRow("WebP, animated, by Pillow") << QStringLiteral("webp-animated-pillow.webp") << QSize(640, 512) << 1 << 2 << true << 0 << false;
        QTest::newRow("WebP, animated, by ImageMagick") << QStringLiteral("webp-animated-imagemagick.webp") << QSize(640, 512) << 1 << 2 << true << 0 << false;
        QTest::newRow("WebP, animated, cut in the chunk that says its size") << QStringLiteral("webp-animated-pillow.webp") << QSize(640, 512) << 1 << 2 << true << 29 << true;
        QTest::newRow("WebP, still, cut before its size") << QStringLiteral("still.webp") << QSize(640, 512) << 1 << 2 << true << 20 << false;
        QTest::newRow("WebP, still, lossless, cut before its size") << QStringLiteral("lossless.webp") << QSize(640, 512) << 1 << 2 << true << 20 << false;
        QTest::newRow("ICO, a PNG in it") << QStringLiteral("png.ico") << QSize(640, 512) << 1 << 2 << false << 0 << true;
        QTest::newRow("CUR, a PNG in it") << QStringLiteral("png.cur") << QSize(640, 512) << 1 << 2 << false << 0 << true;
        QTest::newRow("GIF, a first frame smaller than the screen") << QStringLiteral("gif-first-frame-smaller-than-screen.gif") << QSize(2400, 2100) << 19 << 20 << true << 19 << false;
        QTest::newRow("GIF, a screen of no size") << QStringLiteral("no-screen.gif") << QSize(640, 512) << 1 << 2 << true << 19 << false;
        QTest::newRow("XBM by another name") << QStringLiteral("xbm.txt") << QSize(1200, 400) << 1 << 2 << true << 10 << false;
        QTest::newRow("XBM with no ending") << QStringLiteral("xbm") << QSize(1200, 400) << 1 << 2 << true << 10 << false;
        QTest::newRow("JPEG 2000, samples two steps apart") << QStringLiteral("apart.jp2") << QSize(400, 240) << 1 << 2 << true << 0 << false;
        QTest::newRow("JPEG 2000, samples two steps apart, a bare codestream") << QStringLiteral("apart.j2k") << QSize(400, 240) << 1 << 2 << true << 0 << false;
        QTest::newRow("JPEG 2000, samples two steps apart, cut before they are said") << QStringLiteral("apart.jp2") << QSize(400, 240) << 1 << 2 << true << 100 << true;
    }
    void sizeSaidIsNotTheOneTaken()
    {
        QFETCH(QString, name);
        QFETCH(QSize, size);
        QFETCH(int, small);
        QFETCH(int, enough);
        QFETCH(bool, said);
        QFETCH(int, rest);
        QFETCH(bool, either);
        const QString path = dir.filePath(name);
        QVERIFY(writeSizeSaidOtherwise(path, size));
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        QImageReader::setAllocationLimit(enough);
        QString problem;
        QCOMPARE(Picture::load(path, {}, OutputMode::Stereo, &problem).original.size(), size); // a good picture
        QImageReader::setAllocationLimit(small);
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        if (said) {
            QVERIFY2(problem.startsWith(QStringLiteral("The picture, %1 by %2 pixels, is larger than this program can read.").arg(size.width()).arg(size.height())), qPrintable(problem));
        } else {
            QCOMPARE(problem, eitherWay(QSize()));
        }
        QVERIFY(QFile::resize(path, rest ? rest : QFileInfo(path).size() / 2));
        for (int now : {enough, 0}) {
            QImageReader::setAllocationLimit(now);
            QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
            if (either && now > 0) {
                QCOMPARE(problem, eitherWay(QSize()));
            } else {
                QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be read: ")) && problem.endsWith(QStringLiteral(" The file may be damaged.")), qPrintable(problem));
            }
        }
    }

    // Qt's XBM reader says a size of any file with two definitions of numbers in its first lines (row 1374): of a C header it is
    // told as before, as damaged; of an XBM, whose array of hexadecimal values follows, it is the picture's
    void headerThatIsNoPicture_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<bool>("picture");
        const QByteArray two = "#define MAX_WIDTH 16384\n#define MAX_HEIGHT 16384\n", bits = "static char p_bits[] = {\n 0x00, 0x01";
        QTest::newRow("two definitions") << QStringLiteral("limits.h") << two << false;
        QTest::newRow("two definitions after a comment") << QStringLiteral("limits.h") << QByteArray("/* limits\n   of an encoder */\n") + two << false;
        QTest::newRow("two definitions and a function") << QStringLiteral("limits.h") << two + "int width(int);\n" << false;
        QTest::newRow("two definitions and an array of other numbers") << QStringLiteral("limits.c") << two + "static const int steps[] = { 1, 2, 3 };\n" << false;
        QTest::newRow("two definitions, named as an XBM") << QStringLiteral("limits.xbm") << two << false;
        QTest::newRow("an XBM cut in its array") << QStringLiteral("p") << two + bits << true;
        QTest::newRow("an XBM cut in its array, by its ending") << QStringLiteral("p.xbm") << two + bits << true;
        QTest::newRow("an XBM with a comment and a hot spot") << QStringLiteral("p.txt")
                                                             << "/* a picture */\n" + two + "#define p_x_hot 3\n#define p_y_hot 4\n/* its bits */\nstatic unsigned char my-p.1_bits[2097152] = { /* a row */ 0x00" << true;
        QTest::newRow("an XBM of X10, 16 bits a value") << QStringLiteral("p.txt") << two + "static short p_bits[]={0x0000," << true;
    }
    void headerThatIsNoPicture()
    {
        QFETCH(QString, name);
        QFETCH(QByteArray, text);
        QFETCH(bool, picture);
        const QString path = dir.filePath(name);
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(text) == text.size());
        file.close();
        QCOMPARE(QImageReader(path, "xbm").size(), QSize(16384, 16384)); // its reader says so of each
        QString problem;
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        if (picture) {
            QVERIFY2(problem.startsWith(QStringLiteral("The picture, 16384 by 16384 pixels, is larger than this program can read.")), qPrintable(problem));
        } else {
            QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be read: ")) && problem.endsWith(QStringLiteral(" The file may be damaged.")), qPrintable(problem));
        }
    }

    // A PSD whose header says the bitmap mode with 8 bits a channel, which no picture has: its reader says a size and no depth, and
    // reads it at no limit, so it is damaged and not a picture that may be too large
    void damagedHeaderThatSaysASize()
    {
        const QString path = dir.filePath(QStringLiteral("mode-and-depth.psd"));
        const char head[] = "8BPS\0\1\0\0\0\0\0\0\0\3\0\0\0\xc8\0\0\1\xe0\0\x08\0\0"; // 3 channels, 200 rows, 480 columns, 8 bits, mode 0
        const QByteArray bytes = QByteArray(head, 26) + QByteArray(12 + 2 + 3 * 480 * 200, '\0'); // no palette, resources or layers; no compression
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
        file.close();
        QImageReader reader(path);
        QCOMPARE(reader.format(), QByteArray("psd"));
        QCOMPARE(reader.size(), QSize(480, 200));
        QCOMPARE(reader.imageFormat(), QImage::Format_Invalid);
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        for (int now : {limit, 0}) {
            QImageReader::setAllocationLimit(now);
            QString problem;
            QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
            QVERIFY2(problem.startsWith(QStringLiteral("The picture could not be read: ")) && problem.endsWith(QStringLiteral(" The file may be damaged.")), qPrintable(problem));
        }
    }

    // Qt's WBMP reader knows a file by its whole length, so no reader knows one cut short; asked by its ending it still says the
    // size, and one over the limit is told by it, within the limit as damaged
    void cutPictureKnownByItsEnding()
    {
        const QString path = dir.filePath(QStringLiteral("cut.wbmp"));
        QVERIFY(realPair().scaled(1200, 400).convertToFormat(QImage::Format_Mono).save(path) && QFile::resize(path, QFileInfo(path).size() / 2));
        QVERIFY(QImageReader(path).format().isEmpty());
        const int limit = QImageReader::allocationLimit();
        const auto back = qScopeGuard([limit] { QImageReader::setAllocationLimit(limit); });
        QString problem;
        QImageReader::setAllocationLimit(1);
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QVERIFY2(problem.startsWith(QStringLiteral("The picture, 1200 by 400 pixels, is larger than this program can read.")), qPrintable(problem));
        QImageReader::setAllocationLimit(limit);
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QVERIFY2(problem.endsWith(QStringLiteral(" The file may be damaged.")), qPrintable(problem));
    }

    // A HEIC, a JPEG 2000 and a JPEG XL cut within the boxes that say their size: nobody says it, so neither cause is named alone (row
    // 1316, continuation 11). The reader of a JPEG XL says a size of its files and no depth, so its header is not known to be damaged
    void noSizeSaid_data()
    {
        QTest::addColumn<QByteArray>("format");
        QTest::newRow("HEIC") << QByteArray("heic");
        QTest::newRow("JPEG 2000") << QByteArray("jp2");
        QTest::newRow("JPEG XL") << QByteArray("jxl");
    }
    void noSizeSaid()
    {
        QFETCH(QByteArray, format);
        const QString path = dir.filePath(QStringLiteral("unsaid.") + QString::fromLatin1(format));
        QVERIFY(realPair().scaled(480, 200).save(path) && QFile::resize(path, 45));
        QString problem;
        QVERIFY(Picture::load(path, {}, OutputMode::Stereo, &problem).original.isNull());
        QCOMPARE(problem, eitherWay(QSize()));
    }

    // A JPEG XL or a HEIF turned by its orientation, unmarked, is judged as it is shown (row 1318): its shape and its halves after the
    // turn, from the viewer's route and the thumbnail's alike, in each of the four orientations that turn it a quarter; a
    // pair's eyes are the halves of the picture as shown, and a flat one is handed to the viewer turned as it is shown.
    void turnedJpegXlAndHeif_data()
    {
        QTest::addColumn<QByteArray>("format");
        QTest::addColumn<int>("orientation");
        QTest::addColumn<bool>("tall");
        QTest::addColumn<bool>("pair");
        for (const char *format : {"jxl", "heic"}) {
            for (int orientation : {5, 6, 7, 8}) {
                QTest::addRow("%s, orientation %d, stored tall, shown in the band", format, orientation) << QByteArray(format) << orientation << true << true;
                QTest::addRow("%s, orientation %d, stored in the band, shown tall", format, orientation) << QByteArray(format) << orientation << false << false;
            }
        }
    }
    void turnedJpegXlAndHeif()
    {
        QFETCH(QByteArray, format);
        QFETCH(int, orientation);
        QFETCH(bool, tall);
        QFETCH(bool, pair);
        if (!QImageWriter::supportedImageFormats().contains(format)) {
            QSKIP("KImageFormats' plugin (kimageformat6-plugins) with a writer for this format is needed");
        }
        // stored: the real pair at 2400 wide (in the band), or that picture turned (tall)
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QImage stored = tall ? wide.transformed(QTransform().rotate(-90)) : wide;
        const QString path = dir.filePath(QStringLiteral("turned-%1-%2.%3").arg(orientation).arg(tall ? QStringLiteral("tall") : QStringLiteral("wide"), QString::fromLatin1(format)));
        QImageWriter writer(path, format);
        writer.setTransformation(orientationTurn(orientation));
        QVERIFY2(writer.write(stored), qPrintable(writer.errorString()));
        QImageReader turned(path);
        QCOMPARE(turned.transformation(), orientationTurn(orientation));
        const QImage shown = shownPicture(path);
        QCOMPARE(shown.size(), stored.size().transposed());
        const Picture viewer = Picture::load(path, {}, OutputMode::Stereo);
        const bool thumbnail = Picture::loadPair(path, QSize(256, 256), {}).isStereo();
        QCOMPARE(thumbnail, viewer.isStereo());
        QCOMPARE(viewer.isStereo(), pair);
        if (pair) {
            QVERIFY2(eyesAsShown(viewer, shown), "the eyes are not the halves of the picture as shown");
        } else {
            QCOMPARE(viewer.original.convertToFormat(QImage::Format_RGB32), shown);
        }
    }

    // A JPEG turned by its EXIF orientation, unmarked, is judged as it is shown (row 1318), as the JPEG XL above: Qt's
    // reader keeps the stored orientation unless asked (autoTransform is off by default), and the layer turns the picture
    // it decoded as stored by the file's orientation before its shape and its halves are asked.
    void turnedJpeg_data()
    {
        QTest::addColumn<int>("orientation");
        QTest::addColumn<bool>("tall");
        QTest::addColumn<bool>("pair");
        for (int orientation : {5, 6, 7, 8}) {
            QTest::addRow("orientation %d, stored tall, shown in the band", orientation) << orientation << true << true;
            QTest::addRow("orientation %d, stored in the band, shown tall", orientation) << orientation << false << false;
        }
    }
    void turnedJpeg()
    {
        QFETCH(int, orientation);
        QFETCH(bool, tall);
        QFETCH(bool, pair);
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QImage stored = tall ? wide.transformed(QTransform().rotate(-90)) : wide;
        const QString path = dir.filePath(QStringLiteral("turned-%1-%2.jpg").arg(orientation).arg(tall ? QStringLiteral("tall") : QStringLiteral("wide")));
        QVERIFY(writeTurnedJpeg(path, stored, orientation));
        QCOMPARE(QImageReader(path).transformation(), orientationTurn(orientation));
        const QImage shown = shownPicture(path);
        QCOMPARE(shown.size(), stored.size().transposed());
        const Picture viewer = Picture::load(path, {}, OutputMode::Stereo);
        const bool thumbnail = Picture::loadPair(path, QSize(256, 256), {}).isStereo();
        QCOMPARE(thumbnail, viewer.isStereo());
        QCOMPARE(viewer.isStereo(), pair);
        if (pair) {
            QVERIFY2(eyesAsShown(viewer, shown), "the eyes are not the halves of the picture as shown");
        } else {
            QCOMPARE(viewer.original.convertToFormat(QImage::Format_RGB32), shown);
        }
    }

    // Orientations that mirror or turn a picture half round (EXIF 2, 3, 4) keep its shape and change which half is seen on
    // the left: the eyes of an unmarked pair are the halves of the picture as shown (row 1318).
    void mirroredJpeg_data()
    {
        QTest::addColumn<int>("orientation");
        QTest::newRow("orientation 2, mirrored") << 2;
        QTest::newRow("orientation 3, turned half round") << 3;
        QTest::newRow("orientation 4, flipped") << 4;
    }
    void mirroredJpeg()
    {
        QFETCH(int, orientation);
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QString path = dir.filePath(QStringLiteral("mirrored-%1.jpg").arg(orientation));
        QVERIFY(writeTurnedJpeg(path, wide, orientation));
        QVERIFY(QImageReader(path).transformation() != QImageIOHandler::TransformationNone);
        const QImage shown = shownPicture(path);
        QCOMPARE(shown.size(), wide.size());
        const Picture viewer = Picture::load(path, {}, OutputMode::Stereo);
        QVERIFY2(eyesAsShown(viewer, shown), "the eyes are not the halves of the picture as shown");
        const Picture thumbnail = Picture::loadPair(path, QSize(256, 256), {});
        QVERIFY(thumbnail.isStereo());
    }

    // The viewer's own reader (Gwenview's adapter: the bytes read with Qt's default, the orientation not applied, then
    // Picture::fromReader() with the file's path): the same verdict and the same eyes as load() (row 1318).
    void turnedOnTheViewersRoute()
    {
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QString path = dir.filePath(QStringLiteral("viewer-turned-6.jpg"));
        QVERIFY(writeTurnedJpeg(path, wide.transformed(QTransform().rotate(-90)), 6));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray header = file.peek(1024 * 1024);
        QImageReader reader(&file);
        const QImage primary = reader.read();
        QCOMPARE(primary.size(), QSize(675, 2400));
        const Picture viewer = Picture::fromReader(path, reader, primary, primary.text(QStringLiteral("Stereo3DLayout")), reader.format(), header, {},
            OutputMode::Stereo);
        QVERIFY2(eyesAsShown(viewer, shownPicture(path)), "the viewer's route does not show the pair as shown");
    }

    // A packing the person gives a turned picture without a mark has its view size guessed from the frame as shown (row
    // 747 and 1318): stored 1080x3840 (the shape of no single picture's pair: half size views) and shown 3840x1080, two
    // 16:9 pictures side by side, so full size views.
    void turnedViewSize()
    {
        const QImage wide = realPair().scaled(3840, 1080, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QString path = dir.filePath(QStringLiteral("turned-view-size.jpg"));
        QVERIFY(writeTurnedJpeg(path, wide.transformed(QTransform().rotate(-90)), 6));
        Picture::Options choice;
        choice.inputLayout = Picture::Layout::SideBySide;
        QVERIFY(Picture::setFileChoice(path, choice));
        QCOMPARE(Picture::fileViewSize(path), Picture::ViewSize::Full);
    }

    // Qt's reader scales a picture as it is stored, before it applies the orientation (QImageReader::read(): the handler's
    // ScaledSize, then the turn): so the second, scaled read of a turned picture asks for the stored shape. Settled here,
    // on Qt's JPEG reader, which scales itself.
    void scaledBeforeTheTurn()
    {
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QString path = dir.filePath(QStringLiteral("scaled-turned-6.jpg"));
        QVERIFY(writeTurnedJpeg(path, wide.transformed(QTransform().rotate(-90)), 6));
        QImageReader reader(path);
        QVERIFY(reader.supportsOption(QImageIOHandler::ScaledSize));
        reader.setAutoTransform(true);
        reader.setScaledSize(QSize(160, 600));
        QCOMPARE(reader.read().size(), QSize(600, 160));
    }

    // A mark past the file's first MiB (row 1316; PNG third edition 14.3.2 and ITU-T T.81 B.1.1.4: a chunk or a marker
    // segment is found by the lengths before it, wherever the writer put it): a PNG with 1.1 MiB of text before its sTER,
    // and a JPS whose descriptor follows 1.1 MiB of other segments, are marked on every route; the drawing they declare a
    // pair is a pair by its mark, never flat by its halves, and no file manager offers it a packing by its shape.
    void markPastOneMiB_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("PNG, sTER after 1.1 MiB of text") << QStringLiteral("far-mark.png");
        QTest::newRow("JPS, the descriptor after 1.1 MiB of segments") << QStringLiteral("far-mark.jpg");
    }
    void markPastOneMiB()
    {
        QFETCH(QString, name);
        const QString path = dir.filePath(name);
        if (name.endsWith(QLatin1String(".png"))) {
            QByteArray png;
            QBuffer buffer(&png);
            QVERIFY(buffer.open(QIODevice::WriteOnly) && twoPictures().save(&buffer, "PNG"));
            // IHDR is the first chunk, 25 bytes after the signature; then the text, then sTER mode 0 (cross-fuse, right eye first)
            const QByteArray text = pngChunk("tEXt", QByteArray("Comment\0", 8) + QByteArray(1100 * 1024, 'x'));
            png.insert(8 + 25, text + pngChunk("sTER", QByteArray("\x00", 1)));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(png) == png.size());
        } else {
            // the descriptor the layer writes when the person saves "side by side" into the file, then 18 segments of
            // 64 KiB put before every other segment
            QVERIFY(twoPictures().save(path, "JPEG", 90));
            Picture::Options choice;
            choice.inputLayout = Picture::Layout::SideBySide;
            QVERIFY(Picture::setFileChoice(path, choice));
            const Picture::SaveResult saved = Picture::saveFileChoice(path);
            QVERIFY2(saved.success, qPrintable(saved.error));
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QByteArray jpeg = file.readAll();
            file.close();
            QVERIFY(jpeg.indexOf("_JPSJPS_") > 0 && jpeg.indexOf("_JPSJPS_") < 1024 * 1024);
            jpeg.insert(2, jpegFiller(18));
            QVERIFY(jpeg.indexOf("_JPSJPS_") > 1024 * 1024);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(jpeg) == jpeg.size());
        }
        QVERIFY(!Picture::hasFileChoice(path));
        messages.clear();
        QVERIFY2(!Picture::unmarkedInPairShape(path), "a marked file is offered a packing by its shape");
        const Picture viewer = Picture::load(path, {}, OutputMode::Stereo);
        QVERIFY2(viewer.isStereo(), qPrintable(messages.join(QLatin1Char('\n'))));
        QVERIFY(viewer.source == Picture::Source::FileMark || viewer.source == Picture::Source::Format);
        QVERIFY(Picture::loadPair(path, QSize(256, 256), {}).isStereo());
        QCOMPARE(halvesLines(), 0);
    }

    // A drawing on a transparent background, in twelve inks from black to white: flat on both routes, its halves two
    // pictures (row 1316). Asked over one ground, the ink as bright as the ground has no edge left: black over black
    // (1.26.0), #6e6e6e to #8c8c8c and the red #e63946 over mid grey (1.26.1, 1.26.2).
    void inkOnTransparency_data()
    {
        QTest::addColumn<QColor>("ink");
        for (const char *ink : {"#000000", "#404040", "#6e6e6e", "#777777", "#808080", "#8c8c8c", "#a0a0a0", "#c0c0c0", "#e63946", "#3daee9",
                 "#2778c8", "#ffffff"}) {
            QTest::newRow(ink) << QColor(QLatin1String(ink));
        }
    }
    void inkOnTransparency()
    {
        QFETCH(QColor, ink);
        const QString path = write(QStringLiteral("ink-%1-on-clear.png").arg(ink.name().mid(1)), inkOnClear(ink));
        messages.clear();
        QVERIFY2(!Picture::load(path, {}, OutputMode::Stereo).isStereo(), qPrintable(messages.join(QLatin1Char('\n'))));
        QVERIFY2(!Picture::loadPair(path, QSize(256, 256), {}).isStereo(), qPrintable(messages.join(QLatin1Char('\n'))));
        QCOMPARE(halvesLines(), 2);
        QVERIFY(said(QStringLiteral("flat: the halves are two pictures")));
    }

    // The save into a file stored turned (row 1318): what the person sees after it, reloaded in any program, are the eyes of
    // before it; a save that cannot give that is refused with its reason, the file untouched and the choice kept. A mark is
    // read for the picture as stored, so an unmarked picture turned by orientation 2, 3, 4, 6 or 8 is refused, whether the
    // person kept a packing, a swap alone or Not 3D; an upright one is saved.
    void savedTurned_data()
    {
        QTest::addColumn<int>("orientation");
        QTest::addColumn<QString>("kept");
        for (int orientation : {1, 2, 3, 4, 6, 8}) {
            for (const char *kept : {"packing", "swap", "not 3D"}) {
                QTest::addRow("orientation %d, %s", orientation, kept) << orientation << QString::fromLatin1(kept);
            }
        }
    }
    void savedTurned()
    {
        QFETCH(int, orientation);
        QFETCH(QString, kept);
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QImage stored = orientation == 6 ? wide.transformed(QTransform().rotate(-90)) : orientation == 8 ? wide.transformed(QTransform().rotate(90)) : wide;
        const QString path = dir.filePath(QStringLiteral("saved-%1-%2.jpg").arg(orientation).arg(kept.left(3)));
        QVERIFY(writeTurnedJpeg(path, stored, orientation));
        QCOMPARE(QImageReader(path).transformation() == QImageIOHandler::TransformationNone, orientation == 1);
        Picture::Options choice;
        if (kept == QLatin1String("packing")) {
            choice.inputLayout = Picture::Layout::SideBySide;
            choice.inputOrder = Picture::EyeOrder::RightFirst;
        } else if (kept == QLatin1String("swap")) {
            choice.swapEyes = true;
        } else {
            choice.view = Picture::View::Mono;
        }
        QVERIFY(Picture::setFileChoice(path, choice));
        const Picture before = Picture::load(path, {}, OutputMode::Stereo);
        QCOMPARE(before.isStereo(), kept != QLatin1String("not 3D"));
        const auto bytes = [&path]() {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const QByteArray was = bytes();
        const Picture::SaveResult saved = Picture::saveFileChoice(path);
        const Picture after = Picture::load(path, {}, OutputMode::Stereo);
        QCOMPARE(after.isStereo(), before.isStereo());
        QVERIFY2(after.left == before.left && after.right == before.right && (before.isStereo() || after.original == before.original),
            "the file shows other eyes after the save than before it");
        QCOMPARE(saved.success, orientation == 1);
        QCOMPARE(Picture::hasFileChoice(path), !saved.success);
        QCOMPARE(bytes() == was, !saved.success);
        if (!saved.success) {
            QVERIFY2(saved.error.startsWith(QStringLiteral("The picture is stored turned")), qPrintable(saved.error));
        }
        QVERIFY(Picture::setFileChoice(path, {}));
    }

    // The files a file manager offers the per-file input menu for by their shape (row 1316): unmarked, a pair's shape as
    // shown (row 1318), not a drawing, whatever the halves decided; a file with a mark, the .pns name, another shape, a
    // turned JPEG shown tall, or a drawing is not among them.
    void unmarkedInPairShape_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("offered");
        QTest::newRow("a drawing judged flat") << QStringLiteral("drawing.png") << true;
        QTest::newRow("a real pair") << QStringLiteral("pair.png") << true;
        QTest::newRow("a JPEG of the drawing") << QStringLiteral("drawing.jpg") << true;
        QTest::newRow("a photograph's shape (4:3)") << QStringLiteral("photo.png") << false;
        QTest::newRow("the .pns name") << QStringLiteral("named.pns") << false;
        QTest::newRow("a PNG marked by sTER") << QStringLiteral("marked.png") << false;
        QTest::newRow("a PNG with an sTER of no mode PNG defines (7): no mark") << QStringLiteral("unknown-mode.png") << true;
        QTest::newRow("a PNG with an sTER whose CRC is wrong: no mark") << QStringLiteral("wrong-crc.png") << true;
        QTest::newRow("a Photo Sphere JPEG (2:1)") << QStringLiteral("sphere.jpg") << false;
        QTest::newRow("a turned JPEG stored tall, shown in the band") << QStringLiteral("turned-tall.jpg") << true;
        QTest::newRow("a turned JPEG stored in the band, shown tall") << QStringLiteral("turned-wide.jpg") << false;
        QTest::newRow("an SVG drawing of a pair's shape") << QStringLiteral("drawing.svg") << false;
        QTest::newRow("a flat drawing as HEIF") << QStringLiteral("drawing.heic") << true;
        QTest::newRow("a 4:3 photo as HEIF, by its boxes") << QStringLiteral("photo.heic") << false;
        QTest::newRow("no such file") << QStringLiteral("absent.png") << false;
    }
    void unmarkedInPairShape()
    {
        QFETCH(QString, name);
        QFETCH(bool, offered);
        QTemporaryDir files;
        QVERIFY(files.isValid());
        const QString path = files.filePath(name);
        const QImage drawing = twoPictures();
        if (name == QLatin1String("drawing.png") || name == QLatin1String("named.pns")) {
            QVERIFY(drawing.save(path, "PNG"));
        } else if (name == QLatin1String("pair.png")) {
            QVERIFY(realPair().save(path, "PNG"));
        } else if (name == QLatin1String("drawing.jpg")) {
            QVERIFY(drawing.save(path, "JPEG", 90));
        } else if (name.endsWith(QLatin1String(".heic"))) {
            if (!QImageWriter::supportedImageFormats().contains("heic")) {
                QSKIP("no HEIF writer on this system");
            }
            QVERIFY(drawing.scaled(name == QLatin1String("photo.heic") ? QSize(640, 480) : QSize(960, 320)).save(path, "HEIC", 90));
        } else if (name == QLatin1String("photo.png")) {
            QVERIFY(drawing.scaled(400, 300).save(path, "PNG"));
        } else if (name == QLatin1String("marked.png") || name == QLatin1String("unknown-mode.png") || name == QLatin1String("wrong-crc.png")) {
            // sTER (PNG Extensions 1.4.0, 3.6), mode 1, right after IHDR, with its CRC; on the drawing, mode 7, which PNG
            // does not define, or mode 1 with a wrong CRC (the chunk is ignored, PNG third edition 13.2, as Qt's reader does)
            QByteArray png;
            QBuffer buffer(&png);
            QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY((name == QLatin1String("marked.png") ? realPair() : drawing).save(&buffer, "PNG"));
            const QByteArray body(name == QLatin1String("unknown-mode.png") ? "sTER\x07" : "sTER\x01", 5);
            QByteArray chunk("\0\0\0\x01", 4);
            const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(body.constData()), uInt(body.size())))
                ^ (name == QLatin1String("wrong-crc.png") ? 0x00ff0000u : 0u);
            chunk += body;
            chunk.append(char(crc >> 24)).append(char((crc >> 16) & 0xff)).append(char((crc >> 8) & 0xff)).append(char(crc & 0xff));
            png.insert(8 + 25, chunk);
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(png) == png.size());
        } else if (name == QLatin1String("turned-tall.jpg")) {
            QByteArray jpeg;
            QBuffer buffer(&jpeg);
            QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY(drawing.transformed(QTransform().rotate(-90)).save(&buffer, "JPEG", 90));
            jpeg.insert(2, exifOrientation(6));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(jpeg) == jpeg.size());
        } else if (name == QLatin1String("turned-wide.jpg")) {
            QVERIFY(writeTurnedJpeg(path, drawing, 6));
        } else if (name == QLatin1String("sphere.jpg")) {
            // a 2:1 picture whose XMP says an equirectangular panorama (Google's Photo Sphere XMP, in APP1)
            QByteArray jpeg;
            QBuffer buffer(&jpeg);
            QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY(realPair().scaled(1600, 800, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(&buffer, "JPEG", 90));
            const QByteArray xmp = QByteArray("http://ns.adobe.com/xap/1.0/\0", 29)
                + "<x xmlns:p='http://ns.google.com/photos/1.0/panorama/' p:ProjectionType='equirectangular'/>";
            QByteArray app1("\xff\xe1", 2);
            app1.append(char((xmp.size() + 2) >> 8)).append(char((xmp.size() + 2) & 0xff));
            jpeg.insert(2, app1 + xmp);
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(jpeg) == jpeg.size());
        } else if (name == QLatin1String("drawing.svg")) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"960\" height=\"300\"><rect x=\"10\" y=\"10\" width=\"200\" height=\"100\"/></svg>");
        }
        QCOMPARE(Picture::unmarkedInPairShape(path), offered);
        if (name == QLatin1String("marked.png")) {
            // the mark is real: the layer reads it
            QCOMPARE(Picture::load(path, {}, OutputMode::Stereo).source, Picture::Source::FileMark);
        }
    }
};

QTEST_GUILESS_MAIN(UnmarkedChoiceTest)
#include "unmarkedchoicetest.moc"
