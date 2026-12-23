// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// heifShownSize(): a HEIF file's shown size from its boxes, without a decode (row 1316), on files built here box by box;
// what the boxes do not settle is left to the reader (an invalid size). heifPictureAlone(): whether the file holds anything
// a reader could take for a mark. heifSampleBits() and jp2Size(): the depth and the size a refused picture is counted at.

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
    void sampleBits_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<int>("expected");
        const QByteArray two("\2", 1), three("\2\3", 2), four("\2\3\4", 3);
        const auto pixi = [](const QByteArray &channels) { return box("pixi", be32(0) + QByteArray(1, char(channels.size())) + channels); };
        const auto nclx = [](quint16 matrix) { return box("colr", "nclx" + be16(1) + be16(13) + be16(matrix) + QByteArray(1, '\x80')); };
        QTest::newRow("8 bits") << file(ispe(40, 30) + pixi("\x8\x8\x8"), three) << 8;
        QTest::newRow("10 bits") << file(ispe(40, 30) + pixi("\xa\xa\xa"), three) << 10;
        QTest::newRow("12 bits, an AVIF") << file(ispe(40, 30) + pixi("\xc"), three, "avif") << 12;
        QTest::newRow("another item's") << file(ispe(40, 30) + pixi("\xa\xa\xa"), two) << 0;
        QTest::newRow("not said") << file(ispe(40, 30), two) << 0;
        QTest::newRow("no channel") << file(ispe(40, 30) + pixi({}), three) << 0;
        QTest::newRow("cut in the box") << file(ispe(40, 30) + box("pixi", be32(0)), three) << 0;
        QTest::newRow("10 bits, BT.709") << file(ispe(40, 30) + pixi("\xa\xa\xa") + nclx(1), four, "avif") << 10;
        QTest::newRow("10 bits that hold 8, YCgCo-Re") << file(ispe(40, 30) + pixi("\xa\xa\xa") + nclx(16), four, "avif") << 0;
        QTest::newRow("a colour profile") << file(ispe(40, 30) + pixi("\xa\xa\xa") + box("colr", "prof" + be16(1) + be16(13) + be16(16)), four) << 10;
        QTest::newRow("empty") << QByteArray() << 0;
    }
    void sampleBits()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(int, expected);
        QBuffer device(&bytes);
        QVERIFY(device.open(QIODevice::ReadOnly));
        QCOMPARE(Stereo::heifSampleBits(device), expected);
        QCOMPARE(device.pos(), 0);
    }
    void jp2_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QSize>("expected");
        QTest::addColumn<int>("components");
        const auto bare = [](quint32 right, quint32 bottom, quint32 left, quint32 top, quint16 count, int across = 1, int down = 1) {
            QByteArray bytes = QByteArray("\xff\x4f\xff\x51", 4) + be16(38 + 3 * count) + be16(0) + be32(right) + be32(bottom) + be32(left) + be32(top) + be32(right) + be32(bottom) + be32(0) + be32(0)
                + be16(count);
            for (int component = 0; component < count; ++component) {
                bytes += QByteArray(1, '\7') + QByteArray(1, char(across)) + QByteArray(1, char(down));
            }
            return bytes;
        };
        // a JP2 of a header box that says another size, which is not read
        const auto boxed = [](const QByteArray &last) {
            const QByteArray ihdr = box("ihdr", be32(77) + be32(99) + be16(3) + QByteArray(4, '\7'));
            return box("jP  ", QByteArray("\r\n\x87\n", 4)) + box("ftyp", "jp2 " + be32(0) + "jp2 ") + box("jp2h", ihdr) + last;
        };
        const QByteArray codestream = bare(4000, 1600, 0, 0, 4), whole = boxed(box("jp2c", bare(4000, 1600, 0, 0, 3) + QByteArray(64, 'c')));
        QTest::newRow("a JP2") << whole << QSize(4000, 1600) << 3;
        QTest::newRow("a JP2 cut in its codestream") << whole.chopped(60) << QSize(4000, 1600) << 3;
        QTest::newRow("a JP2 cut in SIZ") << whole.chopped(64 + 10) << QSize() << 0;
        QTest::newRow("a codestream to the file's end") << boxed(be32(0) + "jp2c" + bare(400, 300, 0, 0, 1)) << QSize(400, 300) << 1;
        QTest::newRow("a codestream of a 64-bit size") << boxed(be32(1) + "jp2c" + be32(0) + be32(16 + 41 + 4) + bare(400, 300, 0, 0, 1)) << QSize(400, 300) << 1;
        QTest::newRow("samples two steps apart") << boxed(box("jp2c", bare(8000, 3200, 0, 0, 3, 2, 2))) << QSize(4000, 1600) << 3;
        QTest::newRow("samples two steps apart across") << bare(8000, 1600, 0, 0, 3, 2, 1) << QSize(4000, 1600) << 3;
        QTest::newRow("samples three steps apart, an uneven grid with an offset") << bare(101, 100, 1, 3, 3, 3, 3) << QSize(33, 33) << 3;
        QTest::newRow("no sample in the area") << bare(3, 300, 1, 0, 3, 200, 1) << QSize() << 3;
        QTest::newRow("samples no step apart") << bare(400, 300, 0, 0, 3, 0, 1) << QSize() << 3;
        QTest::newRow("a bare codestream") << codestream << QSize(4000, 1600) << 4;
        QTest::newRow("an offset in the grid") << bare(4010, 1605, 10, 5, 3) << QSize(4000, 1600) << 3;
        QTest::newRow("a codestream cut short") << codestream.first(41) << QSize() << 0;
        QTest::newRow("an offset past the end") << bare(10, 10, 10, 0, 3) << QSize() << 3;
        QTest::newRow("a JP2 without a codestream") << boxed({}) << QSize() << 0;
        QTest::newRow("a codestream box of something else") << boxed(box("jp2c", QByteArray(64, 'c'))) << QSize() << 0;
        QTest::newRow("no width") << bare(0, 1600, 0, 0, 3) << QSize() << 3;
        QTest::newRow("a HEIF") << file(ispe(40, 30), QByteArray("\2", 1)) << QSize() << 0;
        QTest::newRow("empty") << QByteArray() << QSize() << 0;
    }
    void jp2()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QSize, expected);
        QFETCH(int, components);
        QBuffer device(&bytes);
        QVERIFY(device.open(QIODevice::ReadOnly));
        int found = -1;
        QCOMPARE(Stereo::jp2Size(device, &found), expected);
        QCOMPARE(found, components);
        QCOMPARE(device.pos(), 0);
        // every cut and every changed byte is survived
        for (qsizetype at = 0; at < bytes.size(); ++at) {
            for (char value : {'\0', '\1', '\x7f', '\xff'}) {
                QByteArray changed = bytes;
                changed[at] = value;
                QBuffer damaged(&changed);
                QVERIFY(damaged.open(QIODevice::ReadOnly));
                Stereo::jp2Size(damaged, &found);
                Stereo::heifSampleBits(damaged);
            }
        }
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
    // A HEIF cut in its 'meta' box says nothing by it, also where the cut falls between two of its boxes and what is left reads
    // whole: whether a box that is gone changes the picture is not known
    void cutBetweenTheBoxesOfMeta()
    {
        QByteArray cut = file(ispe(4032, 3024), QByteArray("\2", 1));
        const qsizetype meta = cut.indexOf("meta") - 4;
        const quint32 size = qFromBigEndian<quint32>(cut.constData() + meta);
        cut.truncate(meta + size);
        QBuffer device(&cut);
        QVERIFY(device.open(QIODevice::ReadOnly));
        QCOMPARE(Stereo::heifShownSize(device), QSize(4032, 3024)); // the whole box
        qToBigEndian(quint32(size + 16), cut.data() + meta); // one more box of 16 bytes was in it
        QCOMPARE(Stereo::heifShownSize(device), QSize());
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
