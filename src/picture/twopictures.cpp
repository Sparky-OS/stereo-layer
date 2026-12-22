// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

#include "twopictures_p.h"
#include "stereo-policy.h"

#include <QPainter>

#include <algorithm>

namespace Stereo
{
double TwoPictures::figure() const
{
    double share = 0;
    for (int k = 0; k < 4; k += 2) {
        if (figures[k] >= STEREO_POLICY_TWO_PICTURES_BLOCKS) {
            share = std::max(share, double(figures[k + 1]) / figures[k]);
        }
    }
    return share;
}

QString TwoPictures::words() const
{
    switch (verdict) {
    case STEREO_POLICY_TWO_PICTURES_MATCH:
        return QStringLiteral("pair by shape: halves match");
    case STEREO_POLICY_TWO_PICTURES_TOO_LITTLE:
        return QStringLiteral("pair by shape: too little to compare");
    case STEREO_POLICY_TWO_PICTURES_TWO:
        return QStringLiteral("flat: the halves are two pictures");
    default:
        return QStringLiteral("pair by shape: the halves were not compared");
    }
}

QString TwoPictures::counts() const
{
    const QString over = ground.isEmpty() ? QString() : QStringLiteral(" over ") + ground;
    return QStringLiteral("figure %1 (flat from %2), sample %3x%4%9, left half %5 blocks %6 absent, right half %7 blocks %8 absent")
        .arg(figure(), 0, 'f', 3)
        .arg(STEREO_POLICY_TWO_PICTURES_PERMILLE / 1000.0, 0, 'f', 3)
        .arg(sample.width())
        .arg(sample.height())
        .arg(figures[0])
        .arg(figures[1])
        .arg(figures[2])
        .arg(figures[3])
        .arg(over);
}

QImage twoPicturesSample(const QImage &picture, const QColor &ground)
{
    if (picture.isNull() || picture.width() < 2) {
        return {};
    }
    const int half = picture.width() / 2;
    QImage even = picture.width() % 2 ? picture.copy(0, 0, 2 * half, picture.height()) : picture;
    if (half > STEREO_POLICY_TWO_PICTURES_VIEW) {
        const int width = STEREO_POLICY_TWO_PICTURES_VIEW;
        const int height = std::max(1, qRound(double(picture.height()) * width / half));
        even = even.scaled(2 * width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    if (even.hasAlphaChannel()) {
        // A transparent pixel has no colour of its own (what is stored there is the writer's leftover, unseen), so the
        // sample takes each pixel as it shows over one ground, after the scaling (which mixes neighbours by their
        // opacity): the scaled and the unscaled picture give a transparent pixel the same colour, and two halves whose
        // transparent parts hold different leftovers are compared by what shows. Without this both branches kept the
        // leftovers (measured, row 1311). Which ground is the caller's question (twoPictures()).
        QImage over(even.size(), QImage::Format_RGB32);
        over.fill(ground);
        QPainter painter(&over);
        painter.drawImage(0, 0, even);
        painter.end();
        even = over;
    }
    return even.convertToFormat(QImage::Format_RGB888);
}

TwoPictures twoPicturesOfSample(const QImage &sample)
{
    TwoPictures result;
    if (sample.isNull()) {
        return result;
    }
    const QImage rgb = sample.format() == QImage::Format_RGB888 ? sample : sample.convertToFormat(QImage::Format_RGB888);
    result.sample = rgb.size();
    result.verdict = stereo_policy_picture_two_pictures(rgb.constBits(), rgb.width(), rgb.height(), int(rgb.bytesPerLine()), result.figures);
    return result;
}

TwoPictures twoPictures(const QImage &picture)
{
    const QImage dark = twoPicturesSample(picture, Qt::black);
    TwoPictures over = twoPicturesOfSample(dark);
    if (!picture.hasAlphaChannel()) {
        return over;
    }
    // Any one ground hides the ink that is as bright as it is: over black a black drawing on a transparent background had
    // no edge left and stayed a pair, over mid grey (1.26.1 and 1.26.2) the mid tones and an ordinary red did (row 1316).
    // No ink is as bright as black and as white at once, so the picture is asked over both. Halves that are two pictures
    // over either ground are two pictures; otherwise halves that match over either are views of one scene, and a doubt
    // over both stays a doubt.
    over.ground = QStringLiteral("black");
    const QImage light = twoPicturesSample(picture, Qt::white);
    if (light == dark) {
        // nothing of it is transparent
        over.ground.clear();
        return over;
    }
    TwoPictures other = twoPicturesOfSample(light);
    other.ground = QStringLiteral("white");
    const auto weight = [](const TwoPictures &said) {
        return said.verdict == STEREO_POLICY_TWO_PICTURES_TWO ? 2 : said.verdict == STEREO_POLICY_TWO_PICTURES_MATCH ? 1 : 0;
    };
    return weight(other) > weight(over) ? other : over;
}
}
