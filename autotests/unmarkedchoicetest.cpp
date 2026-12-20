// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// What the halves' question (row 1311) never touches, through the layer's public API only, so that it also runs on a
// layer that asks it of every file: a file the person keeps a swap or one eye for (in the store, or in the older swap
// attribute), and a .pns, are pairs with the choice applied even where their halves are two pictures, no halves line is
// written for them and the line that says the halves are not asked is; a picture that cannot be decoded whole has its
// halves compared from a second, scaled decode on both routes, said in the log with the file's own size (row 1316); a
// JPEG XL turned by its orientation gets one verdict, on its stored shape, as a turned JPEG does (row 1316), in all four
// orientations that turn it; a drawing on a transparent background is flat whatever its ink (row 1316); and which files
// a file manager offers the per-file input menu for by their shape (row 1316). The picture whose halves are two pictures
// is the sample of the first guide drawing (twopictures/, figure 0.337).

#include "picture.h"

#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QLoggingCategory>
#include <QTemporaryDir>
#include <QTest>
#include <QTransform>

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

    // a stored "Swap left and right eyes": a pair, its eyes swapped, in the viewer and in the thumbnail
    void keptSwap()
    {
        const QImage image = twoPictures();
        const QString path = write(QStringLiteral("swapped.png"), image);
        Picture::Options swap;
        swap.swapEyes = true;
        QVERIFY(Picture::setFileChoice(path, swap));
        messages.clear();
        const Picture shown = Picture::load(path, {}, OutputMode::Stereo);
        QVERIFY2(shown.isStereo(), "a file with a kept swap is flat");
        QCOMPARE(shown.left.convertToFormat(QImage::Format_RGB32), image.copy(image.width() / 2, 0, image.width() / 2, image.height()));
        QVERIFY2(Picture::loadPair(path, QSize(256, 256), {}).isStereo(), "its thumbnail is flat");
        QCOMPARE(halvesLines(), 0);
        QCOMPARE(notAskedLines(), 2);
    }

    // a swap an earlier version kept in the file's attribute user.stereo-policy.swap-eyes (still read): kept like a stored one
    void olderSwapAttribute()
    {
        const QImage image = twoPictures();
        const QString path = write(QStringLiteral("swapped-by-attribute.png"), image);
        if (!Picture::setUserSwapEyes(path, true)) {
            QSKIP("the file system here keeps no extended attributes");
        }
        QVERIFY(Picture::userSwapEyes(path));
        messages.clear();
        const Picture shown = Picture::load(path, {}, OutputMode::Stereo);
        QVERIFY2(shown.isStereo(), "a file with the older swap attribute is flat");
        QCOMPARE(shown.left.convertToFormat(QImage::Format_RGB32), image.copy(image.width() / 2, 0, image.width() / 2, image.height()));
        QVERIFY2(Picture::loadPair(path, QSize(256, 256), {}).isStereo(), "its thumbnail is flat");
        QCOMPARE(halvesLines(), 0);
        QCOMPARE(notAskedLines(), 2);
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

    // The whole picture cannot be decoded (Qt's allocation limit, as QT_IMAGEIO_MAXALLOC sets it): it is read again, scaled
    // by JPEG's handler with its halves as wide as the sample, and the halves are compared from that on both routes (row
    // 1316): the drawing is flat and the real pair a pair, as decoded whole, and the line names the file's own size and the
    // second decode.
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
        messages.clear();
        const Picture thumbnail = Picture::loadPair(path, QSize(128, 128), {});
        const Picture viewer = Picture::load(path, {}, OutputMode::Stereo);
        QImageReader::setAllocationLimit(limit);
        const QString lines = messages.join(QLatin1Char('\n'));
        QCOMPARE(thumbnail.isStereo(), !drawing);
        QCOMPARE(viewer.isStereo(), !drawing);
        QVERIFY2(!viewer.original.isNull(), "the viewer's route gets no picture");
        QCOMPARE(viewer.original.width(), 512);
        QCOMPARE(halvesLines(), 2);
        QVERIFY2(said(QStringLiteral("QSize(2400, 750)")) && said(QStringLiteral("the sample is from a second decode at 512x160: the whole picture could not be decoded: ")),
            qPrintable(lines));
        // decoded whole, the same file gets the same verdict
        QCOMPARE(Picture::loadPair(path, QSize(128, 128), {}).isStereo(), !drawing);
        QCOMPARE(Picture::load(path, {}, OutputMode::Stereo).isStereo(), !drawing);
    }

    // A JPEG XL turned by its orientation is judged as a turned JPEG is, on its shape as stored, from the viewer's route and
    // the thumbnail's alike, as Gwenview's own reader judges it (row 1316), in each of the four orientations that turn it a
    // quarter; a flat one is handed to the viewer turned as it is shown, as Qt's reader turns it.
    void turnedJpegXl_data()
    {
        QTest::addColumn<int>("orientation");
        QTest::addColumn<bool>("tall");
        QTest::addColumn<bool>("pair");
        for (int orientation : {5, 6, 7, 8}) {
            QTest::addRow("orientation %d, stored tall, shown in the band", orientation) << orientation << true << false;
            QTest::addRow("orientation %d, stored in the band, shown tall", orientation) << orientation << false << true;
        }
    }
    void turnedJpegXl()
    {
        QFETCH(int, orientation);
        QFETCH(bool, tall);
        QFETCH(bool, pair);
        if (!QImageWriter::supportedImageFormats().contains("jxl")) {
            QSKIP("the JPEG XL image plugin (kimageformat6-plugins) is needed");
        }
        // stored: the real pair at 2400 wide (in the band), or that picture turned (tall)
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QImage stored = tall ? wide.transformed(QTransform().rotate(-90)) : wide;
        const QString path = dir.filePath(QStringLiteral("turned-%1-%2.jxl").arg(orientation).arg(tall ? QStringLiteral("tall") : QStringLiteral("wide")));
        QImageWriter writer(path, "jxl");
        writer.setTransformation(orientationTurn(orientation));
        QVERIFY2(writer.write(stored), qPrintable(writer.errorString()));
        QImageReader turned(path);
        QCOMPARE(turned.transformation(), orientationTurn(orientation));
        turned.setAutoTransform(true);
        const QImage shown = turned.read();
        QCOMPARE(shown.size(), stored.size().transposed());
        const Picture viewer = Picture::load(path, {}, OutputMode::Stereo);
        const bool thumbnail = Picture::loadPair(path, QSize(256, 256), {}).isStereo();
        QCOMPARE(thumbnail, viewer.isStereo());
        QCOMPARE(viewer.isStereo(), pair);
        if (!pair) {
            QCOMPARE(viewer.original.convertToFormat(QImage::Format_RGB32), shown.convertToFormat(QImage::Format_RGB32));
        }
    }

    // a JPEG turned by its EXIF orientation: Qt's reader keeps the stored orientation unless asked (autoTransform is off
    // by default) and the layer does not ask for JPEG, so both routes judge the stored shape: one verdict, but not on the
    // shape a viewer that applies the orientation shows (queue row 1318 holds what that needs)
    void turnedJpeg_data()
    {
        QTest::addColumn<int>("orientation");
        QTest::addColumn<bool>("tall");
        QTest::addColumn<bool>("pair");
        for (int orientation : {5, 6, 7, 8}) {
            QTest::addRow("orientation %d, stored tall, shown in the band", orientation) << orientation << true << false;
            QTest::addRow("orientation %d, stored in the band, shown tall", orientation) << orientation << false << true;
        }
    }
    void turnedJpeg()
    {
        QFETCH(int, orientation);
        QFETCH(bool, tall);
        QFETCH(bool, pair);
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QImage stored = tall ? wide.transformed(QTransform().rotate(-90)) : wide;
        QByteArray jpeg;
        {
            QBuffer buffer(&jpeg);
            QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY(stored.save(&buffer, "JPEG", 90));
        }
        jpeg.insert(2, exifOrientation(quint16(orientation)));
        const QString path = dir.filePath(QStringLiteral("turned-%1-%2.jpg").arg(orientation).arg(tall ? QStringLiteral("tall") : QStringLiteral("wide")));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(jpeg) == jpeg.size());
        file.close();
        QCOMPARE(QImageReader(path).transformation(), orientationTurn(orientation));
        const bool viewer = Picture::load(path, {}, OutputMode::Stereo).isStereo();
        const bool thumbnail = Picture::loadPair(path, QSize(256, 256), {}).isStereo();
        QCOMPARE(thumbnail, viewer);
        QCOMPARE(viewer, pair);
    }

    // A drawing on a transparent background, in black ink or in white: flat on both routes, its halves two pictures
    // (row 1316). Over black the black drawing had no edge left and was a pair by "too little to compare".
    void inkOnTransparency_data()
    {
        QTest::addColumn<QColor>("ink");
        QTest::newRow("black ink") << QColor(Qt::black);
        QTest::newRow("white ink") << QColor(Qt::white);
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

    // The files a file manager offers the per-file input menu for by their shape (row 1316): unmarked, a pair's shape as
    // stored, not a drawing, whatever the halves decided; a file with a mark, the .pns name, another shape, a turned
    // JPEG whose stored shape is tall, or a drawing is not among them.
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
        QTest::newRow("a turned JPEG stored tall") << QStringLiteral("turned-tall.jpg") << false;
        QTest::newRow("an SVG drawing of a pair's shape") << QStringLiteral("drawing.svg") << false;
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
        } else if (name == QLatin1String("photo.png")) {
            QVERIFY(drawing.scaled(400, 300).save(path, "PNG"));
        } else if (name == QLatin1String("marked.png")) {
            // sTER (PNG Extensions 1.4.0, 3.6), mode 1, right after IHDR, with its CRC
            QByteArray png;
            QBuffer buffer(&png);
            QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY(realPair().save(&buffer, "PNG"));
            const QByteArray body("sTER\x01", 5);
            QByteArray chunk("\0\0\0\x01", 4);
            const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(body.constData()), uInt(body.size())));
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
