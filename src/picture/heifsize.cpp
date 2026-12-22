// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

#include "heifsize_p.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QIODevice>
#include <QList>
#include <QSet>
#include <QtEndian>

#include <algorithm>
#include <limits>
#include <optional>

namespace Stereo
{
namespace
{
// The boxes of a picture's properties are small; a 'meta' box that claims more is left to the reader.
constexpr qint64 metaLimit = 16 * 1024 * 1024;

// Reads big-endian fields one after another; a read past the end makes it, and every later one, fail.
class Fields
{
public:
    explicit Fields(QByteArrayView bytes)
        : m_bytes(bytes)
    {
    }
    quint32 take(int count)
    {
        if (!m_good || m_bytes.size() < count) {
            m_good = false;
            return 0;
        }
        quint32 value = 0;
        for (int i = 0; i < count; ++i) {
            value = value << 8 | uchar(m_bytes[i]);
        }
        m_bytes = m_bytes.sliced(count);
        return value;
    }
    bool good() const
    {
        return m_good;
    }
    QByteArrayView rest() const
    {
        return m_good ? m_bytes : QByteArrayView();
    }

private:
    QByteArrayView m_bytes;
    bool m_good = true;
};

struct Box {
    QByteArrayView type;
    QByteArrayView body;
};

// The boxes that fill bytes (ISO/IEC 14496-12, 4.2), or nothing where one does not fit. A 64-bit size does not occur
// inside a 'meta' this small.
std::optional<QList<Box>> boxes(QByteArrayView bytes)
{
    QList<Box> found;
    while (!bytes.isEmpty()) {
        if (bytes.size() < 8) {
            return std::nullopt;
        }
        qsizetype size = qFromBigEndian<quint32>(bytes.data());
        if (size == 0) {
            size = bytes.size();
        }
        if (size < 8 || size > bytes.size()) {
            return std::nullopt;
        }
        found.append({bytes.sliced(4, 4), bytes.sliced(8, size - 8)});
        bytes = bytes.sliced(size);
    }
    return found;
}

// The one box of a type; nothing where it is absent or there are two.
std::optional<QByteArrayView> only(const QList<Box> &list, QByteArrayView type)
{
    std::optional<QByteArrayView> body;
    for (const Box &box : list) {
        if (box.type == type) {
            if (body) {
                return std::nullopt;
            }
            body = box.body;
        }
    }
    return body;
}

QByteArray metaBox(QIODevice &device)
{
    const qint64 end = device.size();
    for (qint64 at = 0; at + 8 <= end;) {
        if (!device.seek(at)) {
            return {};
        }
        const QByteArray start = device.read(16);
        if (start.size() < 8) {
            return {};
        }
        const QByteArrayView type = QByteArrayView(start).sliced(4, 4);
        if (at == 0 && (type != "ftyp" || start.size() < 12 || start.sliced(8, 4) == "avif" || start.sliced(8, 4) == "avis")) {
            return {};
        }
        quint64 size = qFromBigEndian<quint32>(start.constData());
        qint64 head = 8;
        if (size == 1 && start.size() == 16) {
            size = qFromBigEndian<quint64>(start.constData() + 8);
            head = 16;
        } else if (size == 0) {
            size = quint64(end - at);
        }
        if (size < quint64(head) || size > quint64(end - at)) {
            return {};
        }
        if (type == "meta") {
            return qint64(size) <= metaLimit && device.seek(at + head) ? device.read(qint64(size) - head) : QByteArray();
        }
        at += qint64(size);
    }
    return {};
}

QSize sizeFromMeta(const QByteArray &meta)
{
    // 'meta' is a full box: its version and flags stand before its boxes
    if (meta.size() < 4) {
        return {};
    }
    const auto parts = boxes(QByteArrayView(meta).sliced(4));
    if (!parts) {
        return {};
    }
    const auto pitm = only(*parts, "pitm");
    const auto iprp = only(*parts, "iprp");
    const auto groups = iprp ? boxes(*iprp) : std::nullopt;
    const auto ipco = groups ? only(*groups, "ipco") : std::nullopt;
    const auto properties = ipco ? boxes(*ipco) : std::nullopt;
    if (!pitm || !properties) {
        return {};
    }
    Fields primary(*pitm);
    const quint32 primaryItem = (primary.take(4) >> 24) == 0 ? primary.take(2) : primary.take(4);
    if (!primary.good()) {
        return {};
    }
    QSize size;
    bool turned = false;
    for (const Box &group : *groups) {
        if (group.type != "ipma") {
            continue;
        }
        Fields fields(group.body);
        const quint32 versionAndFlags = fields.take(4);
        const int itemBytes = (versionAndFlags >> 24) < 1 ? 2 : 4;
        const int indexBytes = (versionAndFlags & 1) ? 2 : 1;
        const quint32 entries = fields.take(4);
        for (quint32 entry = 0; entry < entries && fields.good(); ++entry) {
            const quint32 item = fields.take(itemBytes);
            const quint32 count = fields.take(1);
            for (quint32 k = 0; k < count && fields.good(); ++k) {
                // the first bit says the property is essential; the rest is its place in 'ipco', from 1, 0 for none
                const quint32 index = fields.take(indexBytes) & (indexBytes == 2 ? 0x7fff : 0x7f);
                if (item != primaryItem || index == 0) {
                    continue;
                }
                if (index > quint32(properties->size())) {
                    return {};
                }
                const Box &property = properties->at(index - 1);
                if (property.type == "ispe") {
                    Fields extents(property.body);
                    extents.take(4);
                    const quint32 width = extents.take(4);
                    const quint32 height = extents.take(4);
                    if (!extents.good() || size.isValid() || width == 0 || height == 0 || std::max(width, height) > quint32(std::numeric_limits<int>::max())) {
                        return {};
                    }
                    size = QSize(int(width), int(height));
                } else if (property.type == "irot") {
                    if (property.body.isEmpty()) {
                        return {};
                    }
                    turned ^= (uchar(property.body[0]) & 1) != 0;
                } else if (property.type == "clap") {
                    return {};
                }
            }
        }
        if (!fields.good()) {
            return {};
        }
    }
    return turned ? size.transposed() : size;
}

bool aloneInMeta(const QByteArray &meta)
{
    if (meta.size() < 4) {
        return false;
    }
    const auto parts = boxes(QByteArrayView(meta).sliced(4));
    if (!parts || std::any_of(parts->cbegin(), parts->cend(), [](const Box &box) {
            return box.type == "grpl";
        })) {
        return false;
    }
    const auto pitm = only(*parts, "pitm");
    const auto iinf = only(*parts, "iinf");
    if (!pitm || !iinf) {
        return false;
    }
    Fields primary(*pitm);
    const quint32 primaryItem = (primary.take(4) >> 24) == 0 ? primary.take(2) : primary.take(4);
    // the tiles the primary picture is made of: its 'dimg' references
    QSet<quint32> own{primaryItem};
    for (const Box &references : *parts) {
        if (references.type != "iref") {
            continue;
        }
        Fields head(references.body);
        const int itemBytes = (head.take(4) >> 24) == 0 ? 2 : 4;
        const auto each = head.good() ? boxes(head.rest()) : std::nullopt;
        if (!each) {
            return false;
        }
        for (const Box &reference : *each) {
            Fields fields(reference.body);
            const quint32 from = fields.take(itemBytes);
            const quint32 count = fields.take(2);
            for (quint32 k = 0; k < count; ++k) {
                const quint32 to = fields.take(itemBytes);
                if (reference.type == "dimg" && from == primaryItem) {
                    own.insert(to);
                }
            }
            if (!fields.good()) {
                return false;
            }
        }
    }
    Fields information(*iinf);
    information.take((information.take(4) >> 24) == 0 ? 2 : 4);
    const auto entries = information.good() ? boxes(information.rest()) : std::nullopt;
    if (!primary.good() || !entries) {
        return false;
    }
    bool found = false;
    for (const Box &entry : *entries) {
        Fields fields(entry.body);
        const quint32 version = fields.take(4) >> 24;
        if (entry.type != "infe" || version < 2) {
            return false;
        }
        const quint32 item = fields.take(version == 2 ? 2 : 4);
        fields.take(2);
        const quint32 type = fields.take(4);
        if (!fields.good() || (!own.contains(item) && type != qFromBigEndian<quint32>("Exif"))) {
            return false;
        }
        found = found || item == primaryItem;
    }
    return found;
}
}

QSize heifShownSize(QIODevice &device)
{
    const qint64 kept = device.pos();
    const QByteArray meta = metaBox(device);
    device.seek(kept);
    return sizeFromMeta(meta);
}

bool heifPictureAlone(QIODevice &device)
{
    const qint64 kept = device.pos();
    const QByteArray meta = metaBox(device);
    device.seek(kept);
    return aloneInMeta(meta);
}
}
