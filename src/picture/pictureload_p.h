// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
#pragma once
#include "picture.h"

namespace Stereo
{
// The file as load() shows it with choices already combined (saveCorrection()'s own rule), both eyes whichever one is kept
// shown: the picture a save compares its result with. The save decodes by no route of its own (row 1318: it did, as a JPS,
// which is never turned, and wrote a mark for eyes the person had not seen into a JPEG stored turned).
Picture shownForSave(const QString &path, const Picture::Options &combined, QString *problem = nullptr);
}
