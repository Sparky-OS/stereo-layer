// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// The halves' question of an unmarked picture in the shape of a pair (row 1311), on the samples of row 1311's sets
// (twopictures/README.md): each sample's verdict and counts as the manifest keeps them, a change that moves a verdict
// failing by the file's name, and the rules no manifest can change: a real pair is never two pictures, and a flat picture
// of the set always is; a flat picture the rule keeps a pair (a file manager's icon grid) is a doubt, kept a pair, and
// named in the manifest with its figure.

#include "stereo-policy.h"
#include "twopictures_p.h"

#include <QRandomGenerator>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QSet>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace
{
// The figure within one block: a count may move by one where another compiler or processor rounds the correlations
// another way (they are sums of floats), and that moves no verdict the manifest keeps (verdicts() checks those). The
// tolerance is one block of the direction that sets the figure, 1/N for N blocks with structure, never less than 0.005.
double tolerance(const QList<int> &figures)
{
    double step = 0;
    for (int k = 0; k < 4; k += 2) {
        if (figures[k] >= STEREO_POLICY_TWO_PICTURES_BLOCKS) {
            step = std::max(step, 1.0 / figures[k]);
        }
    }
    return std::max(step, 0.005);
}
double figureOf(const QList<int> &figures)
{
    double share = 0;
    for (int k = 0; k < 4; k += 2) {
        if (figures[k] >= STEREO_POLICY_TWO_PICTURES_BLOCKS) {
            share = std::max(share, double(figures[k + 1]) / figures[k]);
        }
    }
    return share;
}
}

class TwoPicturesTest : public QObject
{
    Q_OBJECT
private:
    struct Row {
        QString name, kind, verdict;
        int figures[4] = {};
        double figure = 0;
    };
    static QList<Row> manifest()
    {
        QList<Row> rows;
        QFile file(QStringLiteral(TWOPICTURES_DIR "/manifest.tsv"));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return rows;
        }
        while (!file.atEnd()) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            const QStringList f = line.split(QLatin1Char('\t'));
            if (f.size() < 8) {
                continue;
            }
            Row row;
            row.name = f[0];
            row.kind = f[1];
            row.verdict = f[2];
            for (int k = 0; k < 4; ++k) {
                row.figures[k] = f[3 + k].toInt();
            }
            row.figure = f[7].toDouble();
            rows << row;
        }
        return rows;
    }
    static QString words(int verdict)
    {
        return verdict == STEREO_POLICY_TWO_PICTURES_MATCH ? QStringLiteral("match")
            : verdict == STEREO_POLICY_TWO_PICTURES_TWO     ? QStringLiteral("two")
            : verdict == STEREO_POLICY_TWO_PICTURES_TOO_LITTLE ? QStringLiteral("too-little")
                                                              : QStringLiteral("error");
    }
    static QImage sample(const QString &name)
    {
        return QImage(QStringLiteral(TWOPICTURES_DIR "/samples/") + name + QStringLiteral(".png"));
    }
    void rows()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("verdict");
        QTest::addColumn<QList<int>>("figures");
        for (const Row &row : manifest()) {
            QTest::newRow(qPrintable(row.name)) << row.name << row.kind << row.verdict
                                                << QList<int>{ row.figures[0], row.figures[1], row.figures[2], row.figures[3] };
        }
    }
private Q_SLOTS:
    void theManifest()
    {
        const QList<Row> rows = manifest();
        QVERIFY2(rows.size() >= 264, qPrintable(QStringLiteral("%1 rows").arg(rows.size())));
        QSet<QString> kinds;
        for (const Row &row : rows) {
            kinds << row.kind;
        }
        for (const char *kind : { "pair", "pair-by-colours", "flat", "known-pair", "middle", "red-cyan", "red-cyan-missed" }) {
            QVERIFY2(kinds.contains(QLatin1String(kind)), kind);
        }
    }
    void verdicts_data() { rows(); }
    void verdicts()
    {
        QFETCH(QString, name);
        QFETCH(QString, kind);
        QFETCH(QString, verdict);
        const QImage image = sample(name);
        QVERIFY2(!image.isNull(), qPrintable(name + QStringLiteral(": no sample")));
        const Stereo::TwoPictures halves = Stereo::twoPicturesOfSample(image);
        const QString got = words(halves.verdict);
        // the rules first: no manifest can make a real pair flat, or keep a flat picture of the set a pair
        if (kind == QLatin1String("pair") || kind == QLatin1String("pair-by-colours") || kind == QLatin1String("known-pair")) {
            QVERIFY2(halves.verdict != STEREO_POLICY_TWO_PICTURES_TWO,
                qPrintable(name + QStringLiteral(": a pair would be shown flat, ") + halves.counts()));
        } else if (kind == QLatin1String("flat")) {
            QVERIFY2(halves.verdict == STEREO_POLICY_TWO_PICTURES_TWO, qPrintable(name + QStringLiteral(": a flat picture stays a pair, ") + halves.counts()));
        }
        QVERIFY2(got == verdict, qPrintable(name + QStringLiteral(": ") + got + QStringLiteral(" where the manifest keeps ") + verdict + QStringLiteral(", ") + halves.counts()));
    }
    void figures_data() { rows(); }
    void figures()
    {
        QFETCH(QString, name);
        QFETCH(QString, verdict);
        QFETCH(QList<int>, figures);
        const Stereo::TwoPictures halves = Stereo::twoPicturesOfSample(sample(name));
        QCOMPARE(words(halves.verdict), verdict);
        const double kept = figureOf(figures);
        QVERIFY2(std::abs(halves.figure() - kept) <= tolerance(figures),
            qPrintable(name + QStringLiteral(": figure %1 where the manifest keeps %2 (tolerance %3), ").arg(halves.figure()).arg(kept).arg(tolerance(figures))
                + halves.counts()));
    }
    // The reduction from the whole picture: pictures made here at full size (each fixture enlarged three times, and a
    // pair made of one random scene seen from two places) go through the sample maker's scaled branch, as a decode of the
    // whole file does, and keep the verdict; a change of Qt's smooth scaling or of the sample's arithmetic that moves one
    // fails here by the picture's name.
    void reduction_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("verdict");
        QTest::addColumn<QList<int>>("figures");
        for (const Row &row : manifest()) {
            static const QStringList chosen{ QStringLiteral("guide-drawing-01-workflow-six-steps-white"), QStringLiteral("banner-web-page-header-2400x800"),
                QStringLiteral("timeline-3200x1000"), QStringLiteral("473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-side-by-side-3840x1080"),
                QStringLiteral("pov-city-facades-windows-3840x1080"), QStringLiteral("blank-white-3000x1000") };
            if (chosen.contains(row.name)) {
                QTest::newRow(qPrintable(row.name)) << row.name << row.verdict
                                                    << QList<int>{ row.figures[0], row.figures[1], row.figures[2], row.figures[3] };
            }
        }
    }
    void reduction()
    {
        QFETCH(QString, name);
        QFETCH(QString, verdict);
        QFETCH(QList<int>, figures);
        const QImage small = sample(name);
        const QImage whole = small.scaled(small.size() * 3, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QVERIFY(whole.width() / 2 > STEREO_POLICY_TWO_PICTURES_VIEW);
        const QImage reduced = Stereo::twoPicturesSample(whole);
        QCOMPARE(reduced.width(), 2 * STEREO_POLICY_TWO_PICTURES_VIEW);
        const Stereo::TwoPictures halves = Stereo::twoPicturesOfSample(reduced);
        QCOMPARE(words(halves.verdict), verdict);
        QVERIFY2(std::abs(halves.figure() - figureOf(figures)) <= 0.05,
            qPrintable(name + QStringLiteral(": figure %1 at full size, %2 kept").arg(halves.figure()).arg(figureOf(figures))));
    }
    void reductionOfAScene()
    {
        // one scene of random blobs, seen from two places 24 pixels apart (a pair at 3000x1000), and two different scenes
        // side by side (two pictures)
        const auto scene = [](quint32 seed, int width, int height) {
            QImage image(width, height, QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            quint32 state = seed;
            const auto next = [&state]() {
                state = state * 1664525u + 1013904223u;
                return state >> 8;
            };
            for (int k = 0; k < 900; ++k) {
                painter.setBrush(QColor::fromRgb(next() & 0xffffff));
                painter.setPen(Qt::NoPen);
                const int r = 8 + int(next() % 40);
                painter.drawEllipse(QPoint(int(next() % width), int(next() % height)), r, r);
            }
            return image;
        };
        const QImage world = scene(1311, 1524, 1000);
        QImage pair(3000, 1000, QImage::Format_RGB32);
        QImage two(3000, 1000, QImage::Format_RGB32);
        {
            QPainter painter(&pair);
            painter.drawImage(0, 0, world, 0, 0, 1500, 1000);
            painter.drawImage(1500, 0, world, 24, 0, 1500, 1000);
        }
        {
            QPainter painter(&two);
            painter.drawImage(0, 0, world, 0, 0, 1500, 1000);
            painter.drawImage(1500, 0, scene(1314, 1500, 1000));
        }
        const Stereo::TwoPictures matched = Stereo::twoPictures(pair);
        QVERIFY2(matched.verdict == STEREO_POLICY_TWO_PICTURES_MATCH, qPrintable(matched.counts()));
        const Stereo::TwoPictures apart = Stereo::twoPictures(two);
        QVERIFY2(apart.verdict == STEREO_POLICY_TWO_PICTURES_TWO, qPrintable(apart.counts()));
    }
    // A transparent pixel is taken as it shows over the ground asked, black and white (row 1316), in the scaled branch and in the unscaled one: what a
    // writer left under its transparent pixels never counts. Two halves whose transparent parts hold leftover colours (the
    // drawing's white made transparent, red under the left half's, green under the right's) give exactly the sample of the
    // same picture with other leftovers (blue and white), and, within one level of a channel, the sample of the picture
    // whose transparent parts are of the ground's colour: the scaled branch mixes neighbours by their opacity first and lays the result on
    // the ground after, so its rounding differs from mixing the opaque ground by at most two (none over black, where a transparent
    // pixel adds nothing). Unscaled, the opaque picture's sample is the same to the level.
    void transparency_data()
    {
        QTest::addColumn<int>("factor");
        QTest::addColumn<QColor>("ground");
        for (const QColor &ground : {QColor(Qt::black), QColor(Qt::white)}) {
            QTest::addRow("unscaled (halves of 256 pixels), over %s", qPrintable(ground.name())) << 1 << ground;
            QTest::addRow("scaled (halves of 768 pixels), over %s", qPrintable(ground.name())) << 3 << ground;
        }
    }
    void transparency()
    {
        QFETCH(int, factor);
        QFETCH(QColor, ground);
        const QImage drawing = sample(QStringLiteral("guide-drawing-01-workflow-six-steps-white")).convertToFormat(QImage::Format_ARGB32);
        const QImage base = drawing.scaled(drawing.size() * factor, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
        QImage leftovers = base;
        QImage others = base;
        QImage opaque = base;
        for (int y = 0; y < base.height(); ++y) {
            QRgb *a = reinterpret_cast<QRgb *>(leftovers.scanLine(y));
            QRgb *o = reinterpret_cast<QRgb *>(others.scanLine(y));
            QRgb *b = reinterpret_cast<QRgb *>(opaque.scanLine(y));
            for (int x = 0; x < base.width(); ++x) {
                if (qRed(a[x]) > 240 && qGreen(a[x]) > 240 && qBlue(a[x]) > 240) {
                    a[x] = x < base.width() / 2 ? qRgba(255, 0, 0, 0) : qRgba(0, 255, 0, 0);
                    o[x] = x < base.width() / 2 ? qRgba(0, 0, 255, 0) : qRgba(255, 255, 255, 0);
                    b[x] = ground.rgb();
                }
            }
        }
        const QImage sampled = Stereo::twoPicturesSample(leftovers, ground);
        QCOMPARE(sampled, Stereo::twoPicturesSample(others, ground));
        const QImage plain = Stereo::twoPicturesSample(opaque, ground);
        QCOMPARE(sampled.size(), plain.size());
        int most = 0;
        for (int y = 0; y < sampled.height(); ++y) {
            const uchar *s = sampled.constScanLine(y);
            const uchar *g = plain.constScanLine(y);
            for (int i = 0; i < sampled.width() * 3; ++i) {
                most = std::max(most, std::abs(int(s[i]) - int(g[i])));
            }
        }
        QVERIFY2(most <= (factor == 1 ? 0 : 2), qPrintable(QStringLiteral("a channel differs by %1 from the picture on that ground").arg(most)));
    }
    // The verdict of a drawing in one ink on a transparent background (row 1316): its darkness as the ink's opacity, at its
    // own size and three times larger. Each of the inks below is two pictures, as the drawing on white paper
    // is; over one ground alone the ink as bright as it had no edge left to compare (too little to compare: a pair).
    void inkOnTransparency_data()
    {
        QTest::addColumn<QColor>("ink");
        QTest::addColumn<int>("factor");
        for (const QColor &ink : {QColor(Qt::black), QColor(32, 32, 32), QColor(0x404040), QColor(0x6e6e6e), QColor(0x777777), QColor(0x808080), QColor(0x8c8c8c),
                 QColor(0xa0a0a0), QColor(0xc0c0c0), QColor(220, 220, 220), QColor(Qt::white), QColor(0xe63946), QColor(0x3daee9), QColor(0x2778c8),
                 QColor(0, 0, 255)}) {
            for (int factor : {1, 3}) {
                QTest::addRow("ink %s, %dx", qPrintable(ink.name()), factor) << ink << factor;
            }
        }
    }
    void inkOnTransparency()
    {
        QFETCH(QColor, ink);
        QFETCH(int, factor);
        const QImage drawing = sample(QStringLiteral("guide-drawing-01-workflow-six-steps-white")).convertToFormat(QImage::Format_RGB32);
        const QImage paper = drawing.scaled(drawing.size() * factor, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QImage clear(paper.size(), QImage::Format_ARGB32);
        for (int y = 0; y < paper.height(); ++y) {
            const QRgb *in = reinterpret_cast<const QRgb *>(paper.constScanLine(y));
            QRgb *out = reinterpret_cast<QRgb *>(clear.scanLine(y));
            for (int x = 0; x < paper.width(); ++x) {
                const int alpha = 255 - qGray(in[x]);
                out[x] = alpha == 0 ? qRgba(255, 255, 255, 0) : qRgba(ink.red(), ink.green(), ink.blue(), alpha);
            }
        }
        const Stereo::TwoPictures halves = Stereo::twoPictures(clear);
        QVERIFY2(halves.verdict == STEREO_POLICY_TWO_PICTURES_TWO, qPrintable(halves.words() + QStringLiteral("; ") + halves.counts()));
    }
    // The other side of the two grounds: a real pair on a transparent background (its darkness as the opacity of a black, a
    // mid grey or a white ink) is never two pictures. Every pair of the manifest.
    void pairsOnTransparency()
    {
        int asked = 0;
        QStringList two;
        for (const Row &row : manifest()) {
            if (row.kind != QLatin1String("pair") && row.kind != QLatin1String("pair-by-colours")) {
                continue;
            }
            const QImage pair = sample(row.name).convertToFormat(QImage::Format_RGB32);
            for (int ink : {0, 128, 255}) {
                QImage clear(pair.size(), QImage::Format_ARGB32);
                for (int y = 0; y < pair.height(); ++y) {
                    for (int x = 0; x < pair.width(); ++x) {
                        clear.setPixel(x, y, qRgba(ink, ink, ink, 255 - qGray(pair.pixel(x, y))));
                    }
                }
                const Stereo::TwoPictures halves = Stereo::twoPictures(clear);
                if (halves.verdict == STEREO_POLICY_TWO_PICTURES_TWO) {
                    two << QStringLiteral("%1, ink %2: %3").arg(row.name).arg(ink).arg(halves.counts());
                }
                ++asked;
            }
        }
        QVERIFY2(two.isEmpty(), qPrintable(two.join(QLatin1Char('\n'))));
        QVERIFY(asked > 400);
    }
    // Objects cut out against a transparent background, as a program renders them from two cameras: each object is drawn
    // whole in each view, shifted by its own depth, the nearer over the farther, so its outline moves with it. Forty scenes
    // of dark, mid-tone, light and mixed objects: never two pictures.
    void objectsOnTransparency()
    {
        QStringList two;
        for (int scene = 0; scene < 40; ++scene) {
            QRandomGenerator random(1316 + scene);
            struct Object {
                QRectF box;
                QColor colour;
                double shift;
                quint32 seed;
            };
            QList<Object> objects;
            const int count = 5 + int(random.bounded(8u));
            for (int i = 0; i < count; ++i) {
                const int tone = scene % 4 == 0 ? random.bounded(0, 70) : scene % 4 == 1 ? random.bounded(95, 160) : scene % 4 == 2 ? random.bounded(190, 256) : random.bounded(0, 256);
                const double size = 60 + random.bounded(180.0);
                objects.append({QRectF(40 + random.bounded(500.0), random.bounded(260.0), size, size * (0.6 + random.bounded(0.8))),
                                QColor::fromHsv(random.bounded(0, 360), random.bounded(0, 160), std::max(tone, 1)), i * 24.0 / count - 6, random.generate()});
            }
            QImage pair(1600, 500, QImage::Format_ARGB32_Premultiplied);
            pair.fill(Qt::transparent);
            QPainter painter(&pair);
            painter.setRenderHint(QPainter::Antialiasing);
            for (int eye = 0; eye < 2; ++eye) {
                for (const Object &object : objects) {
                    painter.setClipRect(800 * eye, 0, 800, 500);
                    const QRectF box = object.box.translated(800 * eye + (eye ? -object.shift : object.shift), 0);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(object.colour);
                    painter.drawEllipse(box);
                    // the object's own surface: marks that move with it
                    QRandomGenerator marks(object.seed);
                    for (int m = 0; m < 12; ++m) {
                        painter.setBrush(marks.bounded(2u) ? object.colour.lighter(150) : object.colour.darker(150));
                        painter.drawEllipse(box.center() + QPointF((marks.bounded(1.0) - 0.5) * box.width() * 0.6, (marks.bounded(1.0) - 0.5) * box.height() * 0.6),
                                            box.width() / 14, box.height() / 14);
                    }
                }
            }
            painter.end();
            const Stereo::TwoPictures halves = Stereo::twoPictures(pair);
            if (halves.verdict == STEREO_POLICY_TWO_PICTURES_TWO) {
                two << QStringLiteral("scene %1: %2").arg(scene).arg(halves.counts());
            }
        }
        QVERIFY2(two.isEmpty(), qPrintable(two.join(QLatin1Char('\n'))));
    }
    // The sample is Qt's smooth reduction of the whole picture, nothing else (row 1311 continuation 2, "one reduction, the
    // layer's"): a picture of fine detail, where a nearest-pixel reduction gives other pixels, reduces to exactly what
    // QImage::scaled() with Qt::SmoothTransformation gives.
    void sampleIsTheSmoothReduction()
    {
        QImage fine(1600, 500, QImage::Format_RGB32);
        quint32 state = 1316;
        for (int y = 0; y < fine.height(); ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(fine.scanLine(y));
            for (int x = 0; x < fine.width(); ++x) {
                state = state * 1664525u + 1013904223u;
                line[x] = qRgb((state >> 8) & 0xff, (state >> 16) & 0xff, (x + y) & 0xff);
            }
        }
        const QImage expected = fine.scaled(2 * STEREO_POLICY_TWO_PICTURES_VIEW, qRound(500.0 * STEREO_POLICY_TWO_PICTURES_VIEW / 800), Qt::IgnoreAspectRatio,
                                    Qt::SmoothTransformation)
                                    .convertToFormat(QImage::Format_RGB888);
        QCOMPARE(Stereo::twoPicturesSample(fine), expected);
    }
    // The function's own checks come before any product of them: a width beyond its bound is refused before the stride is
    // multiplied (an int product that would overflow), and a sample taller than STEREO_POLICY_TWO_PICTURES_ROWS is refused
    // before the planes are sized.
    void refusesAWidthBeforeItsStride()
    {
        const unsigned char pixel[3] = { 0, 0, 0 };
        QCOMPARE(stereo_policy_picture_two_pictures(pixel, 0x40000000, 1, 3, nullptr), -1);
    }
    void refusesATallSample()
    {
        QImage tall(64, STEREO_POLICY_TWO_PICTURES_ROWS + 1, QImage::Format_RGB888);
        tall.fill(Qt::gray);
        QCOMPARE(stereo_policy_picture_two_pictures(tall.constBits(), tall.width(), tall.height(), int(tall.bytesPerLine()), nullptr), -1);
        QImage tallest(64, STEREO_POLICY_TWO_PICTURES_ROWS, QImage::Format_RGB888);
        tallest.fill(Qt::gray);
        QCOMPARE(stereo_policy_picture_two_pictures(tallest.constBits(), tallest.width(), tallest.height(), int(tallest.bytesPerLine()), nullptr),
            STEREO_POLICY_TWO_PICTURES_TOO_LITTLE);
    }
    // a sample is its own sample: the layer reducing a fixture again changes no pixel, so a program that hands the layer a
    // picture of that size gets the verdict kept here
    void sampleOfASample_data() { rows(); }
    void sampleOfASample()
    {
        QFETCH(QString, name);
        const QImage image = sample(name).convertToFormat(QImage::Format_RGB888);
        QCOMPARE(Stereo::twoPicturesSample(image), image);
    }
    // the function compares, it never reduces: a sample with a half wider than STEREO_POLICY_TWO_PICTURES_VIEW is refused
    void refusesAPicture()
    {
        QImage wide(2 * STEREO_POLICY_TWO_PICTURES_VIEW + 2, 100, QImage::Format_RGB888);
        wide.fill(Qt::gray);
        int figures[4] = { 1, 1, 1, 1 };
        QCOMPARE(stereo_policy_picture_two_pictures(wide.constBits(), wide.width(), wide.height(), int(wide.bytesPerLine()), figures), -1);
        QCOMPARE(figures[0] + figures[1] + figures[2] + figures[3], 0);
        QCOMPARE(stereo_policy_picture_two_pictures(nullptr, 10, 10, 30, nullptr), -1);
        QImage blank(2 * STEREO_POLICY_TWO_PICTURES_VIEW, 120, QImage::Format_RGB888);
        blank.fill(Qt::white);
        QCOMPARE(stereo_policy_picture_two_pictures(blank.constBits(), blank.width(), blank.height(), int(blank.bytesPerLine()), nullptr),
            STEREO_POLICY_TWO_PICTURES_TOO_LITTLE);
    }
};

QTEST_GUILESS_MAIN(TwoPicturesTest)
#include "twopicturestest.moc"
