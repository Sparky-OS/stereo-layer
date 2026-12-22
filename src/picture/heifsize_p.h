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
// Whether the boxes show that the file holds its primary picture and nothing else a reader could take for a mark, a second
// view or a depth map: every item is the primary picture, a tile it is made of ('dimg') or its Exif block, and no entity
// group stands in the file (a stereo pair is one, 'ster', ISO/IEC 23008-12:2025 6.8.5). False where the boxes do not say
// so (XMP, an auxiliary image, a thumbnail, a damaged box): the reader is asked then, which decodes (row 1316). The
// device's position is kept.
bool heifPictureAlone(QIODevice &device);
}
