// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// What the halves' question (row 1311) never touches, through the layer's public API only, so that it also runs on a
// layer that asks it of every file: a file the person keeps a swap or one eye for, and a .pns, are pairs with the choice
// applied even where their halves are two pictures, and no halves line is written for them; a picture that cannot be
// decoded whole is a pair by its shape, said in the log; a JPEG XL turned by its orientation gets one verdict, on the
// shape it is shown at, from the viewer's route and the thumbnail's. The picture whose halves are two pictures is the
// sample of the first guide drawing (twopictures/, figure 0.337).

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
    }

    // the whole picture cannot be decoded (Qt's allocation limit, as QT_IMAGEIO_MAXALLOC sets it): the thumbnail is the
    // shape's pair, from the smaller decode, and the log says the halves were not compared and why
    void notDecodedWhole()
    {
        const QImage big = twoPictures().scaled(2400, 750, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QString path = write(QStringLiteral("big-drawing.jpg"), big, "JPEG");
        QVERIFY(!path.isEmpty());
        const int limit = QImageReader::allocationLimit();
        QImageReader::setAllocationLimit(1);
        messages.clear();
        const Picture thumbnail = Picture::loadPair(path, QSize(256, 256), {});
        QImageReader::setAllocationLimit(limit);
        QVERIFY2(thumbnail.isStereo(), "a picture not decoded whole is flat");
        QCOMPARE(thumbnail.source, Picture::Source::Shape);
        bool said = false;
        for (const QString &line : std::as_const(messages)) {
            said = said || line.contains(QLatin1String("the halves were not compared (the whole picture could not be decoded: "));
        }
        QVERIFY2(said, qPrintable(messages.join(QLatin1Char('\n'))));
        // decoded whole, the same file is flat by its halves
        QVERIFY(!Picture::loadPair(path, QSize(256, 256), {}).isStereo());
    }

    // a JPEG XL turned by its orientation (90 degrees): judged on the shape it is shown at, one verdict from both routes
    void turnedJpegXl_data()
    {
        QTest::addColumn<bool>("tall");
        QTest::addColumn<bool>("pair");
        QTest::newRow("stored tall, shown in the band") << true << true;
        QTest::newRow("stored in the band, shown tall") << false << false;
    }
    void turnedJpegXl()
    {
        QFETCH(bool, tall);
        QFETCH(bool, pair);
        if (!QImageWriter::supportedImageFormats().contains("jxl")) {
            QSKIP("the JPEG XL image plugin (kimageformat6-plugins) is needed");
        }
        // shown: the real pair at 2400 wide (in the band), or that picture turned (tall)
        const QImage wide = realPair().scaled(2400, 675, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QImage shown = tall ? wide : wide.transformed(QTransform().rotate(90));
        const QImage stored = shown.transformed(QTransform().rotate(-90));
        const QString path = dir.filePath(tall ? QStringLiteral("turned-tall.jxl") : QStringLiteral("turned-wide.jxl"));
        QImageWriter writer(path, "jxl");
        writer.setTransformation(QImageIOHandler::TransformationRotate90);
        QVERIFY2(writer.write(stored), qPrintable(writer.errorString()));
        const bool viewer = Picture::load(path, {}, OutputMode::Stereo).isStereo();
        const bool thumbnail = Picture::loadPair(path, QSize(256, 256), {}).isStereo();
        QCOMPARE(thumbnail, viewer);
        QCOMPARE(viewer, pair);
    }

    // a JPEG turned by its EXIF orientation: Qt's reader keeps the stored orientation unless asked (autoTransform is off
    // by default) and the layer does not ask for JPEG, so both routes judge the stored shape: one verdict, but not on the
    // shape a viewer that applies the orientation shows (row 1311 continuation 3 says what that needs)
    void turnedJpeg_data()
    {
        QTest::addColumn<bool>("tall");
        QTest::addColumn<bool>("pair");
        QTest::newRow("stored tall, shown in the band") << true << false;
        QTest::newRow("stored in the band, shown tall") << false << true;
    }
    void turnedJpeg()
    {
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
        jpeg.insert(2, exifOrientation(6));
        const QString path = dir.filePath(tall ? QStringLiteral("turned-tall.jpg") : QStringLiteral("turned-wide.jpg"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(jpeg) == jpeg.size());
        file.close();
        const bool viewer = Picture::load(path, {}, OutputMode::Stereo).isStereo();
        const bool thumbnail = Picture::loadPair(path, QSize(256, 256), {}).isStereo();
        QCOMPARE(thumbnail, viewer);
        QCOMPARE(viewer, pair);
    }
};

QTEST_GUILESS_MAIN(UnmarkedChoiceTest)
#include "unmarkedchoicetest.moc"
