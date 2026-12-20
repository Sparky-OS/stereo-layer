// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// The halves' question of an unmarked picture in the shape of a pair (row 1311), on the samples of row 1311's sets
// (twopictures/README.md): each sample's verdict and counts as the manifest keeps them, a change that moves a verdict
// failing by the file's name, and the rules no manifest can change: a real pair is never two pictures, and a flat picture
// of the set always is; a flat picture the rule keeps a pair (a file manager's icon grid) is a doubt, kept a pair, and
// named in the manifest with its figure.

#include "stereo-policy.h"
#include "twopictures_p.h"

#include <QFile>
#include <QImage>
#include <QSet>
#include <QTest>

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
        QFETCH(QList<int>, figures);
        const Stereo::TwoPictures halves = Stereo::twoPicturesOfSample(sample(name));
        const QList<int> got{ halves.figures[0], halves.figures[1], halves.figures[2], halves.figures[3] };
        QCOMPARE(got, figures);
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
