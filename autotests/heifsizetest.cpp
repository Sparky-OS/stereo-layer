// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// heifShownSize(): a HEIF file's shown size from its boxes, without a decode (row 1316), on files built here box by box;
// what the boxes do not settle is left to the reader (an invalid size). heifPictureAlone(): whether the file holds anything
// a reader could take for a mark.

#include "heifsize_p.h"

#include <QBuffer>
#include <QTest>
#include <QtEndian>

namespace
{
QByteArray be32(quint32 value)
{
    QByteArray bytes(4, '\0');
    qToBigEndian(value, bytes.data());
    return bytes;
}
QByteArray be16(quint16 value)
{
    QByteArray bytes(2, '\0');
    qToBigEndian(value, bytes.data());
    return bytes;
}
QByteArray box(const char *type, const QByteArray &body)
{
    return be32(quint32(8 + body.size())) + type + body;
}
QByteArray ispe(quint32 width, quint32 height)
{
    return box("ispe", be32(0) + be32(width) + be32(height));
}
// the primary item is 2; item 1 is a tile or a thumbnail of 100x100; indices are the primary item's properties
QByteArray file(const QByteArray &properties, const QByteArray &indices, const char *brand = "heic", bool wide = false)
{
    QByteArray ipma = be32(wide ? 0x01000001 : 0) + be32(2);
    const auto item = [wide](quint16 id) {
        return wide ? be32(id) : be16(id);
    };
    const auto places = [wide](const QByteArray &list) {
        QByteArray bytes(1, char(list.size()));
        for (char place : list) {
            // marked essential, which is not part of the place
            bytes += wide ? be16(quint16(0x8000 | uchar(place))) : QByteArray(1, char(0x80 | uchar(place)));
        }
        return bytes;
    };
    ipma += item(1) + places(QByteArray(1, char(1))) + item(2) + places(indices);
    const QByteArray pitm = wide ? be32(0x01000000) + be32(2) : be32(0) + be16(2);
    const QByteArray meta = be32(0) + box("hdlr", QByteArray(24, '\0')) + box("pitm", pitm)
        + box("iprp", box("ipco", ispe(100, 100) + properties) + box("ipma", ipma));
    return box("ftyp", QByteArray(brand, 4) + be32(0) + "mif1") + box("free", QByteArray(10, 'x')) + box("meta", meta) + box("mdat", QByteArray(64, 'p'));
}
}

class HeifSizeTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void size_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QSize>("expected");
        const QByteArray two("\2", 1), twoThree("\2\3", 2);
        const QByteArray quarter = box("irot", QByteArray(1, '\1')), half = box("irot", QByteArray(1, '\2')), three = box("irot", QByteArray(1, '\3'));
        const QByteArray upright = file(ispe(4032, 3024), two);
        QTest::newRow("as stored") << upright << QSize(4032, 3024);
        QTest::newRow("32-bit items, 15-bit places") << file(ispe(4032, 3024), two, "heic", true) << QSize(4032, 3024);
        QTest::newRow("a quarter turn") << file(ispe(1600, 4000) + quarter, twoThree) << QSize(4000, 1600);
        QTest::newRow("three quarter turns") << file(ispe(1600, 4000) + three, twoThree) << QSize(4000, 1600);
        QTest::newRow("half a turn") << file(ispe(4000, 1600) + half, twoThree) << QSize(4000, 1600);
        QTest::newRow("a turn that is another item's") << file(ispe(1600, 4000) + quarter, two) << QSize(1600, 4000);
        QTest::newRow("a clap crop is the reader's") << file(ispe(4000, 1600) + box("clap", QByteArray(32, '\0')), twoThree) << QSize();
        QTest::newRow("an AVIF is the reader's") << file(ispe(4032, 3024), two, "avif") << QSize();
        QTest::newRow("no extents") << file(half, two) << QSize();
        QTest::newRow("a place that is not there") << file(ispe(4032, 3024), QByteArray("\7", 1)) << QSize();
        QTest::newRow("two extents") << file(ispe(4032, 3024) + ispe(10, 10), twoThree) << QSize();
        QTest::newRow("no width") << file(ispe(0, 3024), two) << QSize();
        QTest::newRow("cut in the boxes") << upright.first(upright.size() - 80) << QSize();
        QTest::newRow("not such a file") << QByteArray("\x89PNG\r\n\x1a\n0000IHDR") << QSize();
        QTest::newRow("empty") << QByteArray() << QSize();
    }
    void size()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QSize, expected);
        QBuffer device(&bytes);
        QVERIFY(device.open(QIODevice::ReadOnly));
        device.seek(std::min<qint64>(3, bytes.size()));
        const qint64 kept = device.pos();
        QCOMPARE(Stereo::heifShownSize(device), expected);
        QCOMPARE(device.pos(), kept);
    }
    // the primary picture, its tiles and its Exif block are all the file holds; anything a reader could take for a mark, a
    // second view or a depth map is left to the reader
    void alone_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<bool>("expected");
        const auto item = [](quint16 id, const char *type) {
            return box("infe", be32(0x02000000) + be16(id) + be16(0) + QByteArray(type, 4) + QByteArray(1, '\0'));
        };
        const auto wideItem = [](quint32 id, const char *type) {
            return box("infe", be32(0x03000000) + be32(id) + be16(0) + QByteArray(type, 4) + QByteArray(1, '\0'));
        };
        const auto reference = [](const char *type, quint16 from, const QList<quint16> &to) {
            QByteArray body = be16(from) + be16(quint16(to.size()));
            for (quint16 id : to) {
                body += be16(id);
            }
            return box(type, body);
        };
        const auto whole = [](const QList<QByteArray> &items, const QByteArray &references, const QByteArray &more = {}, const char *type = "iinf") {
            const QByteArray meta = be32(0) + box("hdlr", QByteArray(24, '\0')) + box("pitm", be32(0) + be16(2))
                + box(type, be32(0) + be16(quint16(items.size())) + items.join()) + (references.isEmpty() ? QByteArray() : box("iref", be32(0) + references)) + more;
            return box("ftyp", QByteArray("heic") + be32(0)) + box("meta", meta) + box("mdat", QByteArray(16, 'p'));
        };
        QTest::newRow("one picture") << whole({item(2, "hvc1")}, {}) << true;
        QTest::newRow("a 32-bit item") << whole({wideItem(2, "hvc1")}, {}) << true;
        QTest::newRow("tiles") << whole({item(2, "grid"), item(3, "hvc1"), item(4, "hvc1")}, reference("dimg", 2, {3, 4})) << true;
        QTest::newRow("tiles and Exif") << whole({item(2, "grid"), item(3, "hvc1"), item(5, "Exif")}, reference("dimg", 2, {3}) + reference("cdsc", 5, {2})) << true;
        QTest::newRow("a second picture") << whole({item(2, "hvc1"), item(3, "hvc1")}, {}) << false;
        QTest::newRow("a depth map or a thumbnail") << whole({item(2, "hvc1"), item(3, "hvc1")}, reference("auxl", 3, {2})) << false;
        QTest::newRow("another item's tile") << whole({item(2, "hvc1"), item(3, "hvc1")}, reference("dimg", 4, {3})) << false;
        QTest::newRow("XMP") << whole({item(2, "hvc1"), item(3, "mime")}, reference("cdsc", 3, {2})) << false;
        QTest::newRow("an entity group") << whole({item(2, "hvc1")}, {}, box("grpl", box("ster", be32(0)))) << false;
        QTest::newRow("no primary among the items") << whole({item(5, "Exif")}, {}) << false;
        QTest::newRow("no items box") << whole({item(2, "hvc1")}, {}, {}, "free") << false;
        QTest::newRow("a reference cut short") << whole({item(2, "hvc1")}, box("dimg", be16(2) + be16(4) + be16(3))) << false;
        QTest::newRow("not such a file") << QByteArray("\x89PNG\r\n\x1a\n0000IHDR") << false;
        QTest::newRow("empty") << QByteArray() << false;
    }
    void alone()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(bool, expected);
        QBuffer device(&bytes);
        QVERIFY(device.open(QIODevice::ReadOnly));
        QCOMPARE(Stereo::heifPictureAlone(device), expected);
        QCOMPARE(device.pos(), 0);
        for (qsizetype at = 0; at < bytes.size(); ++at) {
            for (char value : {'\0', '\1', '\x7f', '\xff'}) {
                QByteArray changed = bytes;
                changed[at] = value;
                QBuffer damaged(&changed);
                QVERIFY(damaged.open(QIODevice::ReadOnly));
                Stereo::heifPictureAlone(damaged);
            }
        }
    }
    // every cut and every changed byte of the boxes is survived: a size or none, never a read outside the file
    void damaged()
    {
        const QByteArray whole = file(ispe(4032, 3024) + box("irot", QByteArray(1, '\1')), QByteArray("\2\3", 2));
        for (qsizetype end = 0; end < whole.size(); ++end) {
            QByteArray cut = whole.first(end);
            QBuffer device(&cut);
            QVERIFY(device.open(QIODevice::ReadOnly));
            Stereo::heifShownSize(device);
        }
        for (qsizetype at = 0; at < whole.size(); ++at) {
            for (char value : {'\0', '\1', '\x7f', '\xff'}) {
                QByteArray changed = whole;
                changed[at] = value;
                QBuffer device(&changed);
                QVERIFY(device.open(QIODevice::ReadOnly));
                Stereo::heifShownSize(device);
            }
        }
    }
};

QTEST_GUILESS_MAIN(HeifSizeTest)
#include "heifsizetest.moc"
