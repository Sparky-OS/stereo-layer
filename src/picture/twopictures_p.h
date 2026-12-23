// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

#pragma once

#include <QColor>
#include <QImage>
#include <QSize>
#include <QString>

namespace Stereo
{
// The last safety net's question about an unmarked picture in the shape of a pair (row 1311): are its halves certainly two
// different pictures? stereo_policy_picture_two_pictures() answers it from a sample; the sample is made here, by one
// reduction for every route a picture takes (the viewer's whole decode, a thumbnail's, a program's own image), so that a
// thumbnail and the full picture get one verdict.
struct TwoPictures {
    int verdict = -1; // STEREO_POLICY_TWO_PICTURES_MATCH, _TWO or _TOO_LITTLE; -1 when not asked or not answered
    int figures[4] = {}; // the left half's blocks with structure and how many the right half lacks; then the right's
    QSize sample;
    // the ground a picture with transparency was asked over, "" for an opaque one
    QString ground;
    // the larger absent share of a direction with enough blocks to count (0 when none has)
    double figure() const;
    // the verdict in words, for the log: "pair by shape: halves match", "pair by shape: too little to compare", "flat: the
    // halves are two pictures"
    QString words() const;
    // the figure and the four counts, for the log
    QString counts() const;
};

// The sample of a picture: an odd last column left out, the whole picture reduced to twice
// STEREO_POLICY_TWO_PICTURES_VIEW pixels wide (each half at that width, its height in proportion) with Qt's smooth scaling,
// a picture with transparency drawn over ground, as 8-bit RGB; a picture whose halves are no wider is taken as it is.
QImage twoPicturesSample(const QImage &picture, const QColor &ground = Qt::black);

// The verdict for a picture, through its sample; a picture with transparency is asked over black and over white, and is
// two pictures if either sample says so (row 1316: over one ground the ink as bright as the ground is not seen).
TwoPictures twoPictures(const QImage &picture);

// The verdict for a sample that twoPicturesSample() made (the layer's fixtures hand theirs here).
TwoPictures twoPicturesOfSample(const QImage &sample);
}
