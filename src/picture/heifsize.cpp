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

// Where the body of the file's box of a type begins, in a file whose first box is first ('ftyp' of a HEIF, the signature of a
// JPEG 2000), and the size the box says it has, which a file cut short does not hold; -1 where there is none
qint64 topBoxPlace(QIODevice &device, QByteArrayView first, QByteArrayView wanted, qint64 *bodySize)
{
    const qint64 end = device.size();
    for (qint64 at = 0; at + 8 <= end;) {
        if (!device.seek(at)) {
            return -1;
        }
        const QByteArray start = device.read(16);
        if (start.size() < 8) {
            return -1;
        }
        const QByteArrayView type = QByteArrayView(start).sliced(4, 4);
        if (at == 0 && type != first) {
            return -1;
        }
        quint64 size = qFromBigEndian<quint32>(start.constData());
        qint64 head = 8;
        if (size == 1 && start.size() == 16) {
            size = qFromBigEndian<quint64>(start.constData() + 8);
            head = 16;
        } else if (size == 0) {
            size = quint64(end - at);
        }
        if (size < quint64(head) || size > quint64(std::numeric_limits<qint64>::max())) {
            return -1;
        }
        if (type == wanted) {
            *bodySize = qint64(size) - head;
            return at + head;
        }
        if (size > quint64(end - at)) {
            return -1;
        }
        at += qint64(size);
    }
    return -1;
}

// What that box holds; nothing where the file does not hold it whole
QByteArray topBox(QIODevice &device, QByteArrayView first, QByteArrayView wanted)
{
    qint64 size = 0;
    const qint64 at = topBoxPlace(device, first, wanted, &size);
    return at > 0 && size <= metaLimit && size <= device.size() - at && device.seek(at) ? device.read(size) : QByteArray();
}

// The 'meta' box of a HEIF, of an AVIF too where asked
QByteArray metaBox(QIODevice &device, bool avifToo = false)
{
    if (!avifToo) {
        const QByteArray start = device.seek(0) ? device.read(12) : QByteArray();
        if (start.endsWith("avif") || start.endsWith("avis")) {
            return {};
        }
    }
    return topBox(device, "ftyp", "meta");
}

// The properties of the primary picture, in their order; none where a box is damaged or a place names no property.
QList<Box> primaryProperties(const QByteArray &meta)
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
    QList<Box> own;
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
                own.append(properties->at(index - 1));
            }
        }
        if (!fields.good()) {
            return {};
        }
    }
    return own;
}

QSize sizeFromMeta(const QByteArray &meta)
{
    QSize size;
    bool turned = false;
    const QList<Box> properties = primaryProperties(meta);
    for (const Box &property : properties) {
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

int heifSampleBits(QIODevice &device)
{
    const qint64 kept = device.pos();
    const QByteArray meta = metaBox(device, true);
    device.seek(kept);
    int bits = 0;
    const QList<Box> properties = primaryProperties(meta);
    for (const Box &property : properties) {
        Fields fields(property.body);
        if (property.type == "pixi") {
            fields.take(4);
            bits = fields.take(1) > 0 ? int(fields.take(1)) : 0;
        } else if (property.type == "colr" && fields.take(4) == qFromBigEndian<quint32>("nclx") && (fields.take(4), fields.take(2)) == 16) {
            return 0;
        }
    }
    return bits;
}

QSize jp2Size(QIODevice &device, int *components)
{
    const qint64 kept = device.pos();
    // A bare codestream, or the one in a JP2's 'jp2c' box: the SIZ marker is the first thing in it
    qint64 at = 0, unused = 0;
    if (!device.seek(0) || device.read(4) != QByteArrayView("\xff\x4f\xff\x51")) {
        at = topBoxPlace(device, "jP  ", "jp2c", &unused);
    }
    const QByteArray start = at >= 0 && device.seek(at) ? device.read(45) : QByteArray();
    device.seek(kept);
    QSize size;
    *components = 0;
    if (Fields codestream(start); codestream.take(4) == 0xff4fff51) {
        // Annex A.5.1: the marker's length and the capabilities, the grid's extent, the image's offset in it, the tiles, Csiz,
        // and the first component's depth and its samples' spacing in the grid, XRsiz and YRsiz
        codestream.take(4);
        const quint32 right = codestream.take(4), bottom = codestream.take(4), left = codestream.take(4), top = codestream.take(4);
        for (int k = 0; k < 4; ++k) {
            codestream.take(4);
        }
        *components = int(codestream.take(2));
        codestream.take(1);
        const quint32 across = codestream.take(1), down = codestream.take(1);
        if (codestream.good() && across > 0 && down > 0 && std::max(right, bottom) <= quint32(std::numeric_limits<int>::max())) {
            // The samples on the grid from an edge to the other (Annex B.2, equation B-2), as the reader's library counts them
            const auto samples = [](quint32 from, quint32 to, quint32 step) { return int((quint64(to) + step - 1) / step) - int((quint64(from) + step - 1) / step); };
            if (right > left && bottom > top) {
                size = QSize(samples(left, right, across), samples(top, bottom, down));
            }
        }
    }
    return size.isEmpty() ? QSize() : size;
}

bool heifPictureAlone(QIODevice &device)
{
    const qint64 kept = device.pos();
    const QByteArray meta = metaBox(device);
    device.seek(kept);
    return aloneInMeta(meta);
}
}
