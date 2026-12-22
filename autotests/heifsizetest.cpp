// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// heifShownSize(): a HEIF file's shown size from its boxes, without a decode (row 1316), on files built here box by box;
// what the boxes do not settle is left to the reader (an invalid size).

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
