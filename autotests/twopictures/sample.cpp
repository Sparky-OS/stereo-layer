// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// twopicturessample OUT KIND:FILE... (row 1311): the fixtures of the halves' question. For each file, its sample as the
// layer makes it (twoPicturesSample() of the whole decode) is written to OUT/samples/NAME.png, and its row to standard
// output: name, kind, verdict, the four counts, the figure, the picture's size. KIND says what the file is: pair (a real
// pair), flat (two pictures side by side), known-pair (a flat picture the rule keeps a pair, named with its figure), middle
// (the hard middle, as measured) or red-cyan (an anaglyph the colour test must keep finding). NAME is the file's name
// without its folder; a file named NAME@PREFIX is written as PREFIX--NAME (two files of one name from two folders).

#include "stereo-policy.h"
#include "twopictures_p.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 3) {
        std::fprintf(stderr, "usage: twopicturessample OUT KIND:FILE...\n");
        return 2;
    }
    const QString out = QString::fromLocal8Bit(argv[1]);
    QDir().mkpath(out + QLatin1String("/samples"));
    int failed = 0;
    for (int i = 2; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        const qsizetype colon = arg.indexOf(QLatin1Char(':'));
        const QString kind = arg.left(colon);
        QString path = arg.mid(colon + 1);
        QString prefix;
        if (const qsizetype at = path.lastIndexOf(QLatin1Char('@')); at > 0) {
            prefix = path.mid(at + 1);
            path = path.left(at);
        }
        QImageReader reader(path);
        const QImage picture = reader.read();
        const QString base = QFileInfo(path).completeBaseName();
        const QString name = (prefix.isEmpty() ? QString() : prefix + QLatin1String("--")) + base;
        if (picture.isNull()) {
            std::fprintf(stderr, "%s: %s\n", qPrintable(path), qPrintable(reader.errorString()));
            ++failed;
            continue;
        }
        const QImage sample = Stereo::twoPicturesSample(picture);
        const Stereo::TwoPictures halves = Stereo::twoPicturesOfSample(sample);
        if (!sample.save(out + QLatin1String("/samples/") + name + QLatin1String(".png"), "png", 0)) {
            std::fprintf(stderr, "%s: the sample was not written\n", qPrintable(name));
            ++failed;
            continue;
        }
        const char *verdict = halves.verdict == STEREO_POLICY_TWO_PICTURES_MATCH ? "match"
            : halves.verdict == STEREO_POLICY_TWO_PICTURES_TWO                   ? "two"
            : halves.verdict == STEREO_POLICY_TWO_PICTURES_TOO_LITTLE            ? "too-little"
                                                                                 : "error";
        std::printf("%s\t%s\t%s\t%d\t%d\t%d\t%d\t%.3f\t%dx%d\n", qPrintable(name), qPrintable(kind), verdict, halves.figures[0], halves.figures[1],
            halves.figures[2], halves.figures[3], halves.figure(), picture.width(), picture.height());
    }
    return failed ? 1 : 0;
}
