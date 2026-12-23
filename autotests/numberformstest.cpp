// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

// The one sentence with number forms (row 1373), read from the catalogues as the build compiles them: each language says its
// own form for a number, which needs the language's rule in the compiled catalogue beside its texts.

#include <QTest>
#include <QTranslator>

class NumberFormsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void form_data()
    {
        QTest::addColumn<QString>("locale");
        QTest::addColumn<int>("number");
        QTest::addColumn<QString>("words");
        QTest::newRow("pl, 1") << QStringLiteral("pl") << 1 << QStringLiteral("%n inny plik także");
        QTest::newRow("pl, 2") << QStringLiteral("pl") << 2 << QStringLiteral("%n inne pliki także");
        QTest::newRow("pl, 5") << QStringLiteral("pl") << 5 << QStringLiteral("%n innych plików także");
        QTest::newRow("pl, 12") << QStringLiteral("pl") << 12 << QStringLiteral("%n innych plików także");
        QTest::newRow("pl, 22") << QStringLiteral("pl") << 22 << QStringLiteral("%n inne pliki także");
        for (const char *locale : {"de", "es", "fr", "pt_BR", "ja", "ko", "zh_CN", "zh_TW"}) {
            for (int number : {1, 2, 5}) {
                QTest::addRow("%s, %d", locale, number) << QString::fromLatin1(locale) << number << QStringLiteral("%n");
            }
        }
    }
    void form()
    {
        QFETCH(QString, locale);
        QFETCH(int, number);
        QFETCH(QString, words);
        constexpr auto english = "%n more files were not changed either. Select fewer files to read the reason for each.";
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(TRANSLATIONS_DIR "/%1/stereo-layer_qt.qm").arg(locale)));
        const auto said = [&translator](int n) {
            return translator.translate("Stereo::FileChoiceMenu", english, nullptr, n);
        };
        QVERIFY2(said(number).contains(words) && said(number) != QLatin1String(english), qPrintable(said(number)));
        const bool two = locale == QLatin1String("de") || locale == QLatin1String("es") || locale == QLatin1String("fr") || locale == QLatin1String("pt_BR") || locale == QLatin1String("pl");
        QCOMPARE(said(1) != said(2), two);
    }
};

QTEST_GUILESS_MAIN(NumberFormsTest)
#include "numberformstest.moc"
