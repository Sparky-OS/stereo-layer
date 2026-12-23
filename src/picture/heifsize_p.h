// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

#pragma once
#include <QSize>

class QIODevice;

namespace Stereo
{
// The size a HEIF file's primary picture is shown at, from its boxes alone (ISO/IEC 23008-12: the 'pitm' item's 'ispe'
// property, its sides exchanged by an 'irot' of a quarter turn), without decoding: KImageFormats' HEIF reader decodes the
// whole picture to say its size (2.2 s for 12000x4000; row 1316). Invalid where the boxes do not settle it (no such file,
// an AVIF, whose reader says its size without a decode, a 'clap' crop, a damaged box): the reader is asked then. The
// device's position is kept.
QSize heifShownSize(QIODevice &device);
// The bits a sample of a HEIF's or an AVIF's primary picture has, from its 'pixi' property (ISO/IEC 23008-12, 6.5.6); 0 where
// the boxes do not say, and for the one matrix (16, YCgCo-Re) that keeps 8 bits in 10, which the AVIF reader decodes to 8. The
// device's position is kept.
int heifSampleBits(QIODevice &device);
// The size of a JPEG 2000 picture and the number of its components, from the SIZ marker of its codestream, bare or in the
// 'jp2c' box of a JP2 (ISO/IEC 15444-1, Annex A.5.1), without decoding: KImageFormats' reader says no size of a picture it
// refuses for its size. The size is the first component's, as that reader's is: the grid's, by its samples' spacing in it.
// Invalid, and 0 components, where the file does not say. The device's position is kept.
QSize jp2Size(QIODevice &device, int *components);
// Whether the boxes show that the file holds its primary picture and nothing else a reader could take for a mark, a second
// view or a depth map: every item is the primary picture, a tile it is made of ('dimg') or its Exif block, and no entity
// group stands in the file (a stereo pair is one, 'ster', ISO/IEC 23008-12:2025 6.8.5). False where the boxes do not say
// so (XMP, an auxiliary image, a thumbnail, a damaged box): the reader is asked then, which decodes (row 1316). The
// device's position is kept.
bool heifPictureAlone(QIODevice &device);
}
