// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// What a person sees of an unmarked wide picture (rows 1311 and 1314), through the layer's public API only, so that it also
// runs on a layer without the halves' question: each sample of twopictures/ handed to Picture::fromImages() as a picture
// with no mark, on a 3D screen. A real pair, and a flat picture the rule keeps a pair, are a side-by-side pair by the
// shape, never taken for a red-cyan picture where their halves match (row 1314); a flat picture of the set is flat; a
// hard-middle file is what its measured verdict says; a red-cyan picture the colour test finds is still found. A sample keeps the picture's shape, and the layer's sample of it is itself
// (twopicturestest's sampleOfASample), so this is the decision the full picture gets.

#include "picture.h"
#include "stereo-policy.h"

#include <QFile>
#include <QImage>
#include <QTest>

using Stereo::Picture;

class UnmarkedWideTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void decision_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("verdict");
        QFile file(QStringLiteral(TWOPICTURES_DIR "/manifest.tsv"));
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
        while (!file.atEnd()) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            const QStringList f = line.split(QLatin1Char('\t'));
            if (f.size() >= 3) {
                QTest::newRow(qPrintable(f[0])) << f[0] << f[1] << f[2];
            }
        }
    }
    void decision()
    {
        QFETCH(QString, name);
        QFETCH(QString, kind);
        QFETCH(QString, verdict);
        const QImage sample(QStringLiteral(TWOPICTURES_DIR "/samples/") + name + QStringLiteral(".png"));
        QVERIFY2(!sample.isNull(), qPrintable(name));
        if (stereo_policy_picture_pair_by_shape(sample.width(), sample.height()) != 1) {
            QSKIP("the sample's rounded height takes it out of the shape band; the full picture is decided by twopicturestest");
        }
        const Picture picture = Picture::fromImages(sample, {}, {}, {}, {}, {}, Stereo::OutputMode::Stereo);
        const auto seen = [&picture]() {
            return QStringLiteral("stereo %1, source %2, layout %3, anaglyph %4")
                .arg(picture.isStereo())
                .arg(int(picture.source))
                .arg(int(picture.layout))
                .arg(int(picture.anaglyph));
        };
        // a red-cyan picture the colour test finds, and a real pair it takes for one where the halves are too little to
        // compare (the colour test runs first there, as before row 1314: two wood panels with no structure at the sample)
        if (kind == QLatin1String("red-cyan") || kind == QLatin1String("pair-by-colours")) {
            QVERIFY2(picture.source == Picture::Source::Detection && picture.anaglyph != Picture::AnaglyphColorPair::None,
                qPrintable(name + QStringLiteral(": not found as an anaglyph: ") + seen()));
            return;
        }
        // a red-cyan picture the colour test does not find (before row 1311 too) is decided by its halves like any other
        const bool decided = kind == QLatin1String("middle") || kind == QLatin1String("red-cyan-missed");
        const bool flat = kind == QLatin1String("flat") || (decided && verdict == QLatin1String("two"));
        if (flat) {
            QVERIFY2(!picture.isStereo() && picture.source == Picture::Source::None, qPrintable(name + QStringLiteral(": not flat: ") + seen()));
        } else {
            QVERIFY2(picture.isStereo() && picture.source == Picture::Source::Shape && picture.layout == Picture::Layout::SideBySide
                    && picture.anaglyph == Picture::AnaglyphColorPair::None,
                qPrintable(name + QStringLiteral(": not a side-by-side pair: ") + seen()));
        }
    }
};

QTEST_GUILESS_MAIN(UnmarkedWideTest)
#include "unmarkedwidetest.moc"
