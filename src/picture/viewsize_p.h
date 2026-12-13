// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
#pragma once
#include "picture.h"
#include <QImage>
#include <QSize>
#include <QString>

namespace Stereo
{
// The text a view carries when it is shown at another size than its samples (a half size view of a pair whose packing the
// person chose: Picture::oneViewSize()), "WIDTHxHEIGHT" in the picture's pixels. The name is the declaration's own for the
// same idea, the display size of one view (_KDE_NET_WM_STEREO_CONTENT_ONE_VIEW_SIZE, Daniel, 2026-10-22: "no eye or side,
// just 'one view'"). Empty when the view is shown at its own size.
inline constexpr QLatin1StringView oneViewSizeKey("Stereo3DOneViewSize");

// The size view is shown at: the size it carries in oneViewSizeKey, or its own.
inline QSize shownSize(const QImage &view)
{
    const QString text = view.text(oneViewSizeKey);
    const qsizetype x = text.indexOf(QLatin1Char('x'));
    if (x > 0) {
        bool okWidth = false, okHeight = false;
        const int width = text.left(x).toInt(&okWidth), height = text.mid(x + 1).toInt(&okHeight);
        if (okWidth && okHeight && width > 0 && height > 0) {
            return {width, height};
        }
    }
    return view.size();
}

inline void setShownSize(QImage &view, const QSize &size)
{
    view.setText(oneViewSizeKey, size == view.size() ? QString() : QStringLiteral("%1x%2").arg(size.width()).arg(size.height()));
}

// Picture::fileViewSize() for a caller's own options instead of the file's stored choice (the shared save, which saves
// the file as load(path, options) shows it)
Picture::ViewSize viewSizeFor(const QString &path, const Picture::Options &options);
}
