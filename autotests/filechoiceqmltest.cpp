// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
#include "filechoice.h"
#include "filechoicemenu.h"
#include "picture.h"
#include "stereo-policy.h"
#include <QAbstractItemModel>
#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QImageReader>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QTranslator>
#include <memory>
#include <sys/inotify.h>
#include <unistd.h>

using namespace Stereo;

namespace
{
// Counts how often this program opens the files of a folder while a piece of code runs (inotify, IN_OPEN)
class Opens
{
    int m_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);

public:
    explicit Opens(const QString &path) { m_ok = m_fd >= 0 && inotify_add_watch(m_fd, QFile::encodeName(path).constData(), IN_OPEN) >= 0; }
    ~Opens() { close(m_fd); }
    bool m_ok = false;
    int take()
    {
        alignas(inotify_event) char buffer[4096];
        int opens = 0;
        for (ssize_t size; (size = read(m_fd, buffer, sizeof(buffer))) > 0;) {
            for (ssize_t at = 0; at < size; at += ssize_t(sizeof(inotify_event)) + reinterpret_cast<inotify_event *>(buffer + at)->len) {
                ++opens;
            }
        }
        return opens;
    }
    Q_DISABLE_COPY(Opens)
};

QAction *entry(const QMenu &menu, const QString &text)
{
    const QList<QAction *> all = menu.findChildren<QAction *>();
    for (QAction *action : all) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

// The folders of the per-file store without write permission for as long as this lives: a choice can be read, none kept or removed
class StoreLocked
{
    QStringList m_folders;

public:
    StoreLocked()
    {
        const QString root = qEnvironmentVariable("XDG_STATE_HOME") + QStringLiteral("/stereo-policy");
        m_folders << root;
        QDirIterator folders(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (folders.hasNext()) {
            m_folders << folders.next();
        }
        for (const QString &folder : std::as_const(m_folders)) {
            QFile::setPermissions(folder, QFile::ReadOwner | QFile::ExeOwner);
        }
    }
    ~StoreLocked()
    {
        for (const QString &folder : std::as_const(m_folders)) {
            QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
    }
    Q_DISABLE_COPY(StoreLocked)
};

// One of the menu's two faces on a list of files, opened: the entries chosen by their words, and what it says
class Face
{
    FileChoice m_qml;
    bool m_isQml;

public:
    FileChoiceMenu m_menu;
    QStringList told, changed;
    Face(bool qml, const QStringList &files)
        : m_isQml(qml)
    {
        const auto tell = [this](const QString &message) { told << message; };
        const auto change = [this](const QStringList &paths) { changed << paths; };
        QObject::connect(&m_qml, &FileChoice::failed, &m_qml, tell);
        QObject::connect(&m_qml, &FileChoice::changed, &m_qml, change);
        QObject::connect(&m_menu, &FileChoiceMenu::failed, &m_menu, tell);
        QObject::connect(&m_menu, &FileChoiceMenu::changed, &m_menu, change);
        if (qml) {
            QList<QUrl> urls;
            for (const QString &file : files) {
                urls << QUrl::fromLocalFile(file);
            }
            m_qml.setSources(urls);
            (void)m_qml.saveEnabled(); // read by the menu's entry as it is shown
            (void)m_qml.viewSizeOffered();
        } else {
            m_menu.setFiles(files);
            Q_EMIT m_menu.aboutToShow();
        }
    }
    void swap() { m_isQml ? m_qml.setSwapEyes(!m_qml.swapEyes()) : m_menu.swapEyesAction()->trigger(); }
    void save() { m_isQml ? m_qml.save() : entry(m_menu, m_qml.saveText())->trigger(); }
    void half() { m_isQml ? m_qml.setHalfViews(true) : entry(m_menu, m_qml.halfViewsText())->trigger(); }
    void automatic()
    {
        if (m_isQml) {
            m_qml.choose(QStringLiteral("automatic"));
        } else {
            entry(m_menu, QStringLiteral("Automatic"))->trigger();
        }
    }
    void sideBySide()
    {
        if (m_isQml) {
            m_qml.choose(QStringLiteral("sideBySideLeftFirst"));
        } else {
            entry(m_menu, QStringLiteral("Side by side, left eye first"))->trigger();
        }
    }
    QString toldAll() const { return QStringLiteral("told: ") + told.join(QStringLiteral(" // ")); }
};

QImage barkPair()
{
    return QImage(QStringLiteral(TWOPICTURES_DIR "/samples/473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-side-by-side-3840x1080.png"))
        .convertToFormat(QImage::Format_RGB32)
        .scaled(1920, 540, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// The pair (or the drawing) as a JPEG with an EXIF orientation of its own, 1 for none, or in the format of the suffix
bool writePicture(const QString &path, const QImage &picture, int orientation)
{
    const bool jpeg = path.endsWith(QLatin1String(".jpg"));
    if (!picture.save(path, jpeg ? "JPEG" : nullptr, jpeg ? 92 : -1)) {
        return false;
    }
    if (orientation == 1) {
        return true;
    }
    // an EXIF block with TIFF tag 274 alone
    QByteArray exif = QByteArray::fromHex("ffe100224578696600004d4d002a00000008000101120003000000010003000000000000");
    exif[exif.size() - 7] = char(orientation);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QByteArray bytes = file.readAll();
    file.close();
    bytes.insert(2, exif);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush()
        && QImageReader(path).transformation() != QImageIOHandler::TransformationNone;
}

QByteArray bytesOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
}

// The QML face of the per-file choice (FileChoice and FileChoiceMenu.qml) against the widgets' menu and the store: one
// list in both, the whole list and never a part of it, the same marks, the same writes, and nothing offered for a file
// the store cannot name.
class FileChoiceQmlTest : public QObject
{
    Q_OBJECT
private:
    QTemporaryDir m_dir{QDir::currentPath() + QStringLiteral("/qmlchoice-XXXXXX")};
    QString m_picture;

    // every checkable entry of the widgets' menu in the order it shows them, shown or not, and the swap
    static QStringList widgetEntries(QMenu *menu)
    {
        QStringList texts;
        const QList<QAction *> actions = menu->actions();
        for (QAction *action : actions) {
            if (action->menu()) {
                texts += widgetEntries(action->menu());
            } else if (action->isCheckable()) {
                texts.append(action->text());
            }
        }
        return texts;
    }

    static QStringList modelLabels(QAbstractItemModel *model, bool offeredOnly = false)
    {
        QStringList labels;
        const QHash<int, QByteArray> roles = model->roleNames();
        for (int row = 0; row < model->rowCount(); ++row) {
            if (!offeredOnly || model->data(model->index(row, 0), roles.key("offered")).toBool()) {
                labels.append(model->data(model->index(row, 0), roles.key("label")).toString());
            }
        }
        return labels;
    }

    static QObject *create(QQmlEngine &engine, const QByteArray &qml)
    {
        QQmlComponent component(&engine);
        component.setData(qml, QUrl());
        if (!component.isReady()) {
            qWarning("%s", qPrintable(component.errorString()));
            return nullptr;
        }
        return component.create();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_STATE_HOME", QFile::encodeName(m_dir.filePath(QStringLiteral("state"))));
        qputenv("XDG_CACHE_HOME", QFile::encodeName(m_dir.filePath(QStringLiteral("cache"))));
        m_picture = m_dir.filePath(QStringLiteral("pair.png"));
        QImage image(64, 16, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(m_picture));
    }

    void init()
    {
        qputenv("XDG_STATE_HOME", QFile::encodeName(m_dir.filePath(QStringLiteral("state"))));
        QVERIFY(Picture::setFileChoice(m_picture, {}));
    }

    void oneListInBothFaces()
    {
        // The widgets' menu and the QML type are faces of one list: every entry of the one is in the other, in the same
        // order and words, for a picture and for a video. A subset in QML would fail here.
        FileChoiceMenu menu;
        FileChoice choice;
        for (const bool video : {false, true}) {
            menu.setContent(video ? FileChoiceMenu::Content::Video : FileChoiceMenu::Content::Picture);
            choice.setContent(video ? FileChoice::Video : FileChoice::Picture);
            menu.setFiles({m_picture});
            choice.setSources({QUrl::fromLocalFile(m_picture)});
            QStringList qml;
            for (FileChoiceEntries *group : {choice.top(), choice.whole(), choice.interleaved(), choice.sequence(), choice.anaglyph(), choice.depth()}) {
                qml += modelLabels(group);
                // the two sizes of the views follow the packings they are the sizes of (row 747)
                if (group == choice.whole()) {
                    qml << choice.halfViewsText() << choice.fullViewsText();
                }
            }
            qml.append(choice.swapText());
            const QStringList widgets = widgetEntries(&menu);
            QCOMPARE(qml, widgets);
            QCOMPARE(qml.size(), 30);
            QCOMPARE(choice.title(), menu.title());
            QCOMPARE(choice.sequence()->offered(), video);
        }
        // a picture is offered no packing that needs more than one picture, a video every one
        choice.setContent(FileChoice::Picture);
        QVERIFY(modelLabels(choice.sequence(), true).isEmpty());
        QCOMPARE(modelLabels(choice.sequence()).size(), 4);
        choice.setContent(FileChoice::Video);
        QCOMPARE(modelLabels(choice.sequence(), true).size(), 4);
        // every packing the store can hold is in the list, or is one of the two that nothing chooses by hand
        QSet<int> offered;
        for (FileChoiceEntries *group : {choice.top(), choice.whole(), choice.interleaved(), choice.sequence(), choice.anaglyph(), choice.depth()}) {
            for (int row = 0; row < group->rowCount(); ++row) {
                group->choose(row);
                offered.insert(int(Picture::fileChoice(m_picture).inputLayout));
                QVERIFY(group->data(group->index(row, 0), FileChoiceEntries::ChosenRole).toBool());
            }
        }
        for (int layout = int(Picture::Layout::None); layout <= int(Picture::Layout::DepthSeparate); ++layout) {
            const bool byHand = layout != int(Picture::Layout::MultiView) && layout != int(Picture::Layout::DepthSeparate);
            QVERIFY2(offered.contains(layout) == byHand, qPrintable(QString::number(layout)));
        }
    }

    void theNamesAreTheMarksWords()
    {
        // An entry's name is the Stereo3DLayout word a file's mark uses for the same thing, so the idea has one name: the
        // layer's own mark reader gives, for each name, exactly what the entry keeps for the file. Two entries have no
        // word of a mark: "automatic" (no choice) and the amber and blue pair.
        FileChoice choice;
        choice.setContent(FileChoice::Video);
        choice.setSources({QUrl::fromLocalFile(m_picture)});
        int checked = 0;
        for (FileChoiceEntries *group : {choice.top(), choice.whole(), choice.interleaved(), choice.sequence(), choice.anaglyph(), choice.depth()}) {
            for (int row = 0; row < group->rowCount(); ++row) {
                const QString name = group->data(group->index(row, 0), FileChoiceEntries::EntryIdRole).toString();
                QVERIFY(choice.choose(name));
                QCOMPARE(choice.chosen(), name);
                const Picture::Options kept = Picture::fileChoice(m_picture);
                if (name == QLatin1String("automatic")) {
                    QVERIFY(!Picture::hasFileChoice(m_picture));
                    continue;
                }
                int layout = -1, order = -1, anaglyph = -1;
                const int read = stereo_policy_read_mark(name.toLatin1().constData(), &layout, &order, &anaglyph);
                if (name == QLatin1String("anaglyphAmberBlue")) {
                    QCOMPARE(read, 0);
                    QCOMPARE(kept.anaglyph, Picture::AnaglyphColorPair::AmberBlue);
                    continue;
                }
                QVERIFY2(read == 1, qPrintable(name));
                if (name == QLatin1String("mono")) {
                    QCOMPARE(kept.view, Picture::View::Mono);
                    continue;
                }
                QVERIFY2(int(kept.inputLayout) == layout, qPrintable(name));
                QVERIFY2(int(kept.anaglyph) == anaglyph, qPrintable(name));
                if (layout != STEREO_POLICY_LAYOUT_NONE) {
                    QVERIFY2(int(kept.inputOrder) == order, qPrintable(name));
                }
                ++checked;
            }
        }
        QCOMPARE(checked, 24);
    }

    void choiceIsTheStores()
    {
        FileChoice choice;
        QSignalSpy changed(&choice, &FileChoice::changed);
        QVERIFY(!choice.available());
        QVERIFY(!choice.choose(QStringLiteral("mono")) || changed.isEmpty());
        choice.setSources({QUrl::fromLocalFile(m_picture)});
        QVERIFY(choice.available());
        QCOMPARE(choice.chosen(), QStringLiteral("automatic"));
        QVERIFY(!choice.saveEnabled());
        // by name, as a program's shortcut does
        QVERIFY(choice.choose(QStringLiteral("sideBySideRightFirst")));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.at(0).at(0).toStringList(), QStringList{m_picture});
        QCOMPARE(choice.chosen(), QStringLiteral("sideBySideRightFirst"));
        Picture::Options kept = Picture::fileChoice(m_picture);
        QCOMPARE(kept.inputLayout, Picture::Layout::SideBySide);
        QCOMPARE(kept.inputOrder, Picture::EyeOrder::RightFirst);
        QVERIFY(choice.saveEnabled());
        QVERIFY(!choice.choose(QStringLiteral("no-such-entry")));
        // the widgets' menu shows the same mark at once: one store (the size of the views is found when the menu is
        // about to be shown, row 1316)
        FileChoiceMenu menu;
        menu.setFiles({m_picture});
        Q_EMIT menu.aboutToShow();
        QStringList checked;
        const QList<QAction *> all = menu.findChildren<QAction *>();
        for (QAction *action : all) {
            if (action->isCheckable() && action->isChecked()) {
                checked.append(action->text());
            }
        }
        // and the size of its views, a question for a picture without a mark given side by side (row 747): two
        // pictures side by side at 4:1 are full size views by the guess
        QCOMPARE(checked, (QStringList{QStringLiteral("Side by side, right eye first"), QStringLiteral("Full size views")}));
        // the swap
        choice.setSwapEyes(true);
        QVERIFY(choice.swapEyes());
        QVERIFY(Picture::fileChoice(m_picture).swapEyes);
        QCOMPARE(Picture::fileChoice(m_picture).inputLayout, Picture::Layout::SideBySide);
        // a choice another program made is read on refresh()
        QVERIFY(Picture::setFileChoice(m_picture, {}));
        QVERIFY(choice.swapEyes());
        choice.refresh();
        QVERIFY(!choice.swapEyes());
        QCOMPARE(choice.chosen(), QStringLiteral("automatic"));
        // Not 3D: one flat picture has no eyes to swap
        QVERIFY(choice.choose(QStringLiteral("mono")));
        QCOMPARE(Picture::fileChoice(m_picture).view, Picture::View::Mono);
        QVERIFY(!choice.swapEnabled());
    }

    void noCorrectionOnAFlatPicture()
    {
        // A picture the program shows flat is offered no swap; a swap that is kept can always be taken back
        FileChoice choice;
        choice.setSources({QUrl::fromLocalFile(m_picture)});
        QVERIFY(choice.swapEnabled());
        choice.setShownAsPair(false);
        QVERIFY(!choice.swapEnabled());
        QVERIFY(!choice.saveEnabled());
        Picture::Options swapped;
        swapped.swapEyes = true;
        QVERIFY(Picture::setFileChoice(m_picture, swapped));
        choice.refresh();
        QVERIFY(choice.swapEnabled());
        QVERIFY(choice.swapEyes());
    }

    void aSourceTheStoreCannotName()
    {
        FileChoice choice;
        QSignalSpy changed(&choice, &FileChoice::changed);
        choice.setSources({QUrl(QStringLiteral("https://example.org/pair.jps"))});
        QVERIFY(choice.files().isEmpty());
        QVERIFY(!choice.available());
        QVERIFY(!choice.swapEnabled());
        QVERIFY(!choice.saveEnabled());
        choice.choose(QStringLiteral("mono"));
        choice.setSwapEyes(true);
        QVERIFY(changed.isEmpty());
    }

    void aStoreThatCannotBeWritten()
    {
        QFile blocker(m_dir.filePath(QStringLiteral("blocked")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        FileChoice choice;
        choice.setSources({QUrl::fromLocalFile(m_picture)});
        qputenv("XDG_STATE_HOME", QFile::encodeName(blocker.fileName()));
        choice.refresh();
        QSignalSpy refused(&choice, &FileChoice::failed);
        QSignalSpy changed(&choice, &FileChoice::changed);
        QVERIFY(choice.choose(QStringLiteral("mono")));
        QCOMPARE(refused.count(), 1);
        QVERIFY(refused.at(0).at(0).toString().contains(QStringLiteral("pair.png")));
        QVERIFY(changed.isEmpty());
        // not shown as kept
        QCOMPARE(choice.chosen(), QStringLiteral("automatic"));
    }

    void theMenuInQml()
    {
        // FileChoiceMenu.qml builds its items from the FileChoice: the top-level rows in the widgets' order, a click on
        // an item writes the store, and the marks follow the store. The menu is not open here, so an item's own
        // visible reads false whatever it is set to: the rows are told by the entries' offered.
        QQmlEngine engine;
        const std::unique_ptr<QObject> root(create(engine,
            "import QtQuick\nimport org.sparky.stereo\n"
            "Item {\n"
            "    property alias choice: choice\n"
            "    property alias menu: menu\n"
            "    property var failures: []\n"
            "    function rows() {\n"
            "        let texts = [];\n"
            "        for (let i = 0; i < menu.count; ++i) {\n"
            "            const item = menu.itemAt(i);\n"
            "            if (item.offered !== false) texts.push(item.subMenu ? '>' + item.subMenu.title : (item.text !== undefined ? item.text : '-'));\n"
            "        }\n"
            "        return texts.join('|');\n"
            "    }\n"
            "    function find(menu, name) {\n"
            "        for (let i = 0; i < menu.count; ++i) {\n"
            "            const item = menu.itemAt(i);\n"
            "            if (item.objectName === name) return item;\n"
            "            if (item.subMenu) { const found = find(item.subMenu, name); if (found) return found; }\n"
            "        }\n"
            "        return null;\n"
            "    }\n"
            "    function click(name) { const item = find(menu, name); if (!item) return false; item.triggered(); return true; }\n"
            "    function marked(name) { const item = find(menu, name); return item !== null && item.checked; }\n"
            "    function usable(name) { const item = find(menu, name); return item !== null && item.enabled; }\n"
            "    FileChoice { id: choice; onFailed: message => failures.push(message) }\n"
            "    FileChoiceMenu { id: menu; choice: choice }\n"
            "}\n"));
        QVERIFY(root);
        auto *choice = root->property("choice").value<FileChoice *>();
        QVERIFY(choice);
        choice->setSources({QUrl::fromLocalFile(m_picture)});
        QVariant rows;
        QVERIFY(QMetaObject::invokeMethod(root.get(), "rows", Q_RETURN_ARG(QVariant, rows)));
        const QStringList picture{QStringLiteral("Automatic"), QStringLiteral("Not 3D"), QStringLiteral("-"), QStringLiteral("Side by side, left eye first"),
            QStringLiteral("Side by side, right eye first"), QStringLiteral("Top and bottom, left eye first"), QStringLiteral("Top and bottom, right eye first"),
            QStringLiteral(">Interleaved"), QStringLiteral(">Anaglyph"), QStringLiteral(">Picture and depth"), QStringLiteral("-"),
            QStringLiteral("Swap left and right eyes"), QStringLiteral("-"), QStringLiteral("Save the correction into the file")};
        QCOMPARE(rows.toString().split(QLatin1Char('|')), picture);
        // a video gains the sub-menu of the packings that are not in one picture, where the widgets' menu has it
        choice->setContent(FileChoice::Video);
        QVERIFY(QMetaObject::invokeMethod(root.get(), "rows", Q_RETURN_ARG(QVariant, rows)));
        QStringList video = picture;
        video.insert(8, QStringLiteral(">One view after the other"));
        QCOMPARE(rows.toString().split(QLatin1Char('|')), video);
        choice->setContent(FileChoice::Picture);
        QVERIFY(QMetaObject::invokeMethod(root.get(), "rows", Q_RETURN_ARG(QVariant, rows)));
        QCOMPARE(rows.toString().split(QLatin1Char('|')), picture);

        const auto call = [&root](const char *function, const QString &name) {
            QVariant result;
            QMetaObject::invokeMethod(root.get(), function, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, name));
            return result.toBool();
        };
        QVERIFY(call("marked", QStringLiteral("automatic")));
        QVERIFY(call("click", QStringLiteral("topBottomLeftFirst")));
        QCOMPARE(Picture::fileChoice(m_picture).inputLayout, Picture::Layout::TopAndBottom);
        QVERIFY(call("marked", QStringLiteral("topBottomLeftFirst")));
        QVERIFY(!call("marked", QStringLiteral("automatic")));
        // an entry in a sub-menu
        QVERIFY(call("click", QStringLiteral("anaglyphGreenMagenta")));
        QCOMPARE(Picture::fileChoice(m_picture).anaglyph, Picture::AnaglyphColorPair::GreenMagenta);
        QVERIFY(call("marked", QStringLiteral("anaglyphGreenMagenta")));
        QVERIFY(!call("marked", QStringLiteral("topBottomLeftFirst")));
        // the save is offered once a choice is kept, and no swap on a picture shown flat
        QVERIFY(call("usable", QStringLiteral("save")));
        QVERIFY(call("usable", QStringLiteral("swap-eyes")));
        choice->setShownAsPair(false);
        QVERIFY(!call("usable", QStringLiteral("swap-eyes")));
        // a choice of the other kind of file is still shown as the file's, never hidden
        Picture::Options frames;
        frames.inputLayout = Picture::Layout::FrameSequential;
        QVERIFY(Picture::setFileChoice(m_picture, frames));
        choice->refresh();
        QVERIFY(QMetaObject::invokeMethod(root.get(), "rows", Q_RETURN_ARG(QVariant, rows)));
        QCOMPARE(rows.toString().split(QLatin1Char('|')), video);
        QVERIFY(call("marked", QStringLiteral("frameSequentialLeftFirst")));
        QVERIFY(root->property("failures").toList().isEmpty());
    }

    void theChoiceFollowsARenamedFile()
    {
        // A program with a FileChoice keeps a file's choice with it when the desktop's file jobs rename it, and
        // changed() says so for the file it names, whichever comes first: the new source or the carry.
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            QSKIP("no session bus in this run: the follower is tested where the suite has one (dbus-run-session)");
        }
        const QString from = m_dir.filePath(QStringLiteral("before.png"));
        const QString to = m_dir.filePath(QStringLiteral("after.png"));
        QVERIFY(QFile::copy(m_picture, from));
        FileChoice choice;
        choice.setSources({QUrl::fromLocalFile(from)});
        QVERIFY(choice.choose(QStringLiteral("mono")));
        QSignalSpy changed(&choice, &FileChoice::changed);
        QSignalSpy refused(&choice, &FileChoice::failed);
        QVERIFY(QFile::rename(from, to));
        // the program's own model names the new file first, as a folder view does
        choice.setSources({QUrl::fromLocalFile(to)});
        QCOMPARE(choice.chosen(), QStringLiteral("automatic"));
        QDBusMessage message = QDBusMessage::createSignal(QStringLiteral("/"), QStringLiteral("org.kde.KDirNotify"), QStringLiteral("FileMoved"));
        message << QUrl::fromLocalFile(from).toString() << QUrl::fromLocalFile(to).toString();
        QVERIFY(bus.send(message));
        QVERIFY(changed.wait(5000));
        QCOMPARE(changed.at(0).at(0).toStringList(), QStringList{to});
        QCOMPARE(choice.chosen(), QStringLiteral("mono"));
        QVERIFY(!Picture::hasFileChoice(from));
        QVERIFY(refused.isEmpty());
        // a copy carries nothing: no announcement of a move, and the copy has no choice
        const QString copy = m_dir.filePath(QStringLiteral("copy.png"));
        QVERIFY(QFile::copy(to, copy));
        choice.setSources({QUrl::fromLocalFile(copy)});
        QCOMPARE(choice.chosen(), QStringLiteral("automatic"));
        QVERIFY(!Picture::hasFileChoice(copy));
        QCOMPARE(Picture::fileChoice(to).view, Picture::View::Mono);
    }

    void enable3DInBothFaces()
    {
        // The program's "Enable 3D" has one wording in both faces, is checked when made, and is not the file's "Not 3D"
        // (a correction of one file, kept in the store): two ideas, two names.
        Enable3DAction widgets;
        QQmlEngine engine;
        const std::unique_ptr<QObject> action(create(engine, "import QtQuick\nimport org.sparky.stereo\nEnable3DAction {}"));
        QVERIFY(action);
        QCOMPARE(action->property("text").toString(), widgets.text());
        QCOMPARE(action->property("toolTip").toString(), widgets.toolTip());
        QCOMPARE(action->objectName(), widgets.objectName());
        QCOMPARE(widgets.objectName(), QStringLiteral("stereo_enable_3d"));
        QVERIFY(widgets.isCheckable() && widgets.isChecked());
        QVERIFY(action->property("checkable").toBool() && action->property("checked").toBool());
        QVERIFY(!widgets.toolTip().isEmpty());
        FileChoiceMenu menu;
        const QStringList entries = widgetEntries(&menu);
        QVERIFY(!entries.contains(widgets.text()));
        QVERIFY(widgets.text() != entries.at(1));
        // toggled by the person, it says so, and nothing is written to the store
        const QDir store(m_dir.filePath(QStringLiteral("state/stereo-policy/files")));
        const QStringList before = store.entryList(QDir::Files, QDir::Name);
        QSignalSpy toggled(&widgets, &QAction::toggled);
        widgets.trigger();
        QCOMPARE(toggled.count(), 1);
        QVERIFY(!widgets.isChecked());
        QCOMPARE(store.entryList(QDir::Files, QDir::Name), before);
    }

    void theViewSizeInBothFaces()
    {
        // Row 747: a picture without a mark given side by side has a size of views to choose, in both faces, from one
        // state: the guess first (a 16:9 frame holds half size views), the person's word after; a video never.
        QImage frame(64, 36, QImage::Format_RGB32);
        frame.fill(Qt::red);
        const QString path = m_dir.filePath(QStringLiteral("half.png"));
        QVERIFY(frame.save(path));
        FileChoice choice;
        FileChoiceMenu menu;
        choice.setSources({QUrl::fromLocalFile(path)});
        menu.setFiles({path});
        const auto action = [&menu](const QString &text) -> QAction * {
            const QList<QAction *> all = menu.findChildren<QAction *>();
            for (QAction *candidate : all) {
                if (candidate->text() == text) {
                    return candidate;
                }
            }
            return nullptr;
        };
        QAction *half = action(choice.halfViewsText());
        QAction *full = action(choice.fullViewsText());
        QVERIFY(half && full);
        // the menu is open from here on: what it shows is found then (row 1316)
        Q_EMIT menu.aboutToShow();
        // no packing chosen: no size to choose
        QVERIFY(!choice.viewSizeOffered());
        QVERIFY(!half->isVisible() && !full->isVisible());
        QVERIFY(choice.choose(QStringLiteral("sideBySideLeftFirst")));
        menu.setFiles({path});
        QVERIFY(choice.viewSizeOffered());
        QVERIFY(choice.halfViews());
        QVERIFY(half->isVisible() && half->isChecked() && !full->isChecked());
        // the person's word, from the widgets' face, read by the QML face
        full->trigger();
        QCOMPARE(Picture::fileViewSize(path), Picture::ViewSize::Full);
        choice.refresh();
        QVERIFY(choice.viewSizeOffered() && !choice.halfViews());
        QVERIFY(full->isChecked() && !half->isChecked());
        // and back from the QML face
        choice.setHalfViews(true);
        menu.setFiles({path});
        QCOMPARE(Picture::fileViewSize(path), Picture::ViewSize::Half);
        QVERIFY(half->isChecked());
        // a video's views are sized by its stream: the question is not offered
        choice.setContent(FileChoice::Video);
        menu.setContent(FileChoiceMenu::Content::Video);
        QVERIFY(!choice.viewSizeOffered());
        QVERIFY(!half->isVisible() && !full->isVisible());
        QVERIFY(Picture::setFileChoice(path, {}));
        QCOMPARE(Picture::fileViewSize(path), Picture::ViewSize::Unknown);
    }

    // Row 1316: the swap and the save are per file, never per list. A program that shows several files, some as pairs
    // and some flat, and says "shown as a pair" for the list (Dolphin +stereo3d11 did) gets the swap written only into
    // the files the layer shows as pairs: a flat drawing selected beside a real pair is never given a swap, and stays flat.
    void aSwapOnlyForThePairs()
    {
        const QString pair = m_dir.filePath(QStringLiteral("list-pair.png"));
        const QString drawing = m_dir.filePath(QStringLiteral("list-drawing.png"));
        QVERIFY(QImage(QStringLiteral(TWOPICTURES_DIR "/samples/473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-side-by-side-3840x1080.png"))
                    .scaled(1920, 540, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                    .save(pair));
        QVERIFY(QImage(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png")).save(drawing));
        QVERIFY(Picture::setFileChoice(pair, {}) && Picture::setFileChoice(drawing, {}));
        QVERIFY(Picture::loadPair(pair, QSize(256, 256), {}).isStereo());
        QVERIFY(!Picture::loadPair(drawing, QSize(256, 256), {}).isStereo());
        FileChoiceMenu menu;
        menu.setFiles({pair, drawing});
        menu.setShownAsPair(true);
        QAction *swap = nullptr;
        const QList<QAction *> all = menu.findChildren<QAction *>();
        for (QAction *action : all) {
            if (action->text() == FileChoice().swapText()) {
                swap = action;
            }
        }
        QVERIFY(swap && swap->isEnabled() && !swap->isChecked());
        swap->trigger();
        QVERIFY(Picture::fileChoice(pair).swapEyes);
        QVERIFY2(!Picture::hasFileChoice(drawing), "the swap was written into the flat drawing");
        QVERIFY(!Picture::loadPair(drawing, QSize(256, 256), {}).isStereo());
        QVERIFY(!Picture::load(drawing, {}, OutputMode::Stereo).isStereo());
        // and taken back from the same list
        menu.setFiles({pair, drawing});
        QVERIFY(swap->isEnabled() && swap->isChecked());
        swap->trigger();
        QVERIFY(!Picture::hasFileChoice(pair) && !Picture::hasFileChoice(drawing));
    }

    // Row 1316: a file of the list the layer cannot judge (a video among pictures, in a program that says one word for the
    // list) is never dropped without a word: failed() names it with the reason, and the pair still gets its swap.
    void aFileThatCannotBeJudgedIsTold()
    {
        const QString pair = m_dir.filePath(QStringLiteral("told-pair.png"));
        const QString other = m_dir.filePath(QStringLiteral("told-pair-2.png"));
        const QString video = m_dir.filePath(QStringLiteral("told-film.mkv"));
        const QImage bark = QImage(QStringLiteral(TWOPICTURES_DIR "/samples/473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-side-by-side-3840x1080.png"));
        QVERIFY(bark.save(pair) && bark.save(other));
        {
            QFile file(video);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(QByteArray::fromHex("1a45dfa3") + QByteArray(200, 'v')) > 0);
        }
        for (FileChoiceMenu::Content content : {FileChoiceMenu::Content::Picture, FileChoiceMenu::Content::Video}) {
            FileChoiceMenu menu;
            QStringList told;
            connect(&menu, &FileChoiceMenu::failed, this, [&told](const QString &message) {
                told << message;
            });
            menu.setContent(content);
            menu.setFiles({pair, video, other});
            menu.setShownAsPair(true);
            menu.swapEyesAction()->trigger();
            QVERIFY(Picture::fileChoice(pair).swapEyes && Picture::fileChoice(other).swapEyes);
            QVERIFY(!Picture::hasFileChoice(video));
            QVERIFY2(told.size() == 1 && told.first().contains(QStringLiteral("told-film.mkv")) && told.first().contains(QStringLiteral("The picture could not be read: ")),
                qPrintable(told.join(QLatin1Char('\n'))));
            // a video given a packing by the person is known to be a pair, and one alone is the program's word
            Picture::Options given;
            given.inputLayout = Picture::Layout::TopAndBottom;
            QVERIFY(Picture::setFileChoice(video, given));
            QVERIFY(Picture::setFileChoice(pair, {}) && Picture::setFileChoice(other, {}));
            told.clear();
            menu.setFiles({pair, video, other});
            menu.swapEyesAction()->trigger();
            QVERIFY(told.isEmpty() && Picture::fileChoice(video).swapEyes);
            QVERIFY(Picture::setFileChoice(video, {}) && Picture::setFileChoice(pair, {}) && Picture::setFileChoice(other, {}));
        }
    }

    // Rows 1316 and 1318: the save is offered for every file that keeps a choice, and its answer comes when it is chosen:
    // the file is written, or failed() names it with the reason, for one file selected alone as for several; the file and
    // the choice stay then. An entry that is not offered with no word of why leaves the person with nothing.
    void theSaveAnswersWhenItIsChosen_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("pair");
        QTest::addColumn<int>("orientation");
        QTest::addColumn<QString>("kept");
        QTest::addColumn<QString>("reason"); // empty: written
        const QString turned = QStringLiteral("is stored turned"), format = QStringLiteral("this file has another format. To have it in a file, save a copy"),
                      flat = QStringLiteral("is not shown in 3D");
        QTest::newRow("pair, packing") << "ans-1.jpg" << true << 1 << "sbs" << QString();
        QTest::newRow("pair, swap") << "ans-2.jpg" << true << 1 << "swap" << QString();
        QTest::newRow("pair, not 3D") << "ans-3.jpg" << true << 1 << "mono" << QString();
        QTest::newRow("pair turned, packing") << "ans-4.jpg" << true << 3 << "sbs" << turned;
        QTest::newRow("pair turned, swap") << "ans-5.jpg" << true << 3 << "swap" << turned;
        QTest::newRow("pair turned, not 3D") << "ans-6.jpg" << true << 3 << "mono" << turned;
        QTest::newRow("another format, packing") << "ans-7.bmp" << true << 1 << "sbs" << format;
        QTest::newRow("another format, swap") << "ans-8.bmp" << true << 1 << "swap" << format;
        // the format is said first, by the first bytes: no decode for a file no mark goes into
        QTest::newRow("another format, a drawing") << "ans-13.bmp" << false << 1 << "swap" << format;
        QTest::newRow("drawing, swap") << "ans-9.png" << false << 1 << "swap" << flat;
        QTest::newRow("drawing, not 3D") << "ans-10.png" << false << 1 << "mono" << flat;
        QTest::newRow("drawing turned, not 3D") << "ans-11.jpg" << false << 3 << "mono" << flat;
        QTest::newRow("damaged, swap") << "ans-12.jpg" << true << 0 << "swap" << "The file may be damaged.";
    }

    void theSaveAnswersWhenItIsChosen()
    {
        QFETCH(QString, name);
        QFETCH(bool, pair);
        QFETCH(int, orientation);
        QFETCH(QString, kept);
        QFETCH(QString, reason);
        const QImage picture = pair ? barkPair() : QImage(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png"));
        Picture::Options choice;
        choice.swapEyes = kept == QLatin1String("swap");
        choice.inputLayout = kept == QLatin1String("sbs") ? Picture::Layout::SideBySide : Picture::Layout::None;
        choice.view = kept == QLatin1String("mono") ? Picture::View::Mono : Picture::View::Stereo;
        for (const bool qml : {false, true}) {
            for (const bool video : {false, true}) {
                // a file that carries no mark, given as a video: the answer speaks of a video, not of another picture format
                if (video && !name.endsWith(QLatin1String(".bmp"))) {
                    continue;
                }
                const QString why = video ? QStringLiteral("into pictures only, and this is a video") : reason;
                const QString path = m_dir.filePath(QStringLiteral("%1%2-").arg(qml).arg(video) + name);
                QVERIFY(writePicture(path, picture, std::max(orientation, 1)));
                if (orientation == 0) {
                    QFile file(path);
                    QVERIFY(file.resize(300));
                }
                QVERIFY(Picture::setFileChoice(path, choice));
                const QByteArray before = bytesOf(path);
                QStringList told, changed;
                bool offered = false;
                const auto tell = [&told](const QString &message) {
                    told << message;
                };
                if (qml) {
                    FileChoice list;
                    connect(&list, &FileChoice::failed, this, tell);
                    connect(&list, &FileChoice::changed, this, [&changed](const QStringList &paths) {
                        changed << paths;
                    });
                    list.setContent(video ? FileChoice::Video : FileChoice::Picture);
                    list.setSources({QUrl::fromLocalFile(path)});
                    offered = list.saveEnabled();
                    list.save();
                } else {
                    FileChoiceMenu menu;
                    connect(&menu, &FileChoiceMenu::failed, this, tell);
                    connect(&menu, &FileChoiceMenu::changed, this, [&changed](const QStringList &paths) {
                        changed << paths;
                    });
                    menu.setFiles({path});
                    menu.setContent(video ? FileChoiceMenu::Content::Video : FileChoiceMenu::Content::Picture);
                    Q_EMIT menu.aboutToShow();
                    QAction *save = entry(menu, FileChoice().saveText());
                    QVERIFY(save);
                    offered = save->isEnabled();
                    // the entry says what it does, whatever its answer will be
                    QCOMPARE(save->toolTip(), FileChoice().saveToolTip());
                    save->trigger();
                }
                QVERIFY2(offered, "a file that keeps a choice is not offered the save");
                if (reason.isEmpty()) {
                    QVERIFY2(told.isEmpty(), qPrintable(told.join(QLatin1Char('\n'))));
                    QCOMPARE(changed, QStringList{path});
                    QVERIFY(bytesOf(path) != before);
                    QVERIFY(!Picture::hasFileChoice(path));
                } else {
                    QVERIFY2(told.size() == 1 && told.first().contains(name) && told.first().contains(QStringLiteral("its correction is kept"))
                            && told.first().contains(why), qPrintable(QStringLiteral("told: ") + told.join(QLatin1Char('\n'))));
                    QVERIFY(changed.isEmpty());
                    QVERIFY(bytesOf(path) == before);
                    QVERIFY(Picture::hasFileChoice(path));
                }
                QVERIFY(Picture::setFileChoice(path, {}));
            }
        }
    }

    // Several files: each is answered, the one that keeps no choice too (row 1316, continuation 10)
    void theSaveAnswersForEachFile()
    {
        const QString good = m_dir.filePath(QStringLiteral("each-good.jpg")), turned = m_dir.filePath(QStringLiteral("each-turned.jpg")),
                      drawing = m_dir.filePath(QStringLiteral("each-drawing.png")), other = m_dir.filePath(QStringLiteral("each-other.bmp")),
                      none = m_dir.filePath(QStringLiteral("each-none.jpg"));
        QVERIFY(writePicture(good, barkPair(), 1) && writePicture(turned, barkPair(), 3) && writePicture(other, barkPair(), 1) && writePicture(none, barkPair(), 1));
        QVERIFY(writePicture(drawing, QImage(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png")), 1));
        Picture::Options swap;
        swap.swapEyes = true;
        for (const QString &path : {good, turned, drawing, other}) {
            QVERIFY(Picture::setFileChoice(path, swap));
        }
        FileChoiceMenu menu;
        QStringList told, changed;
        connect(&menu, &FileChoiceMenu::failed, this, [&told](const QString &message) {
            told << message;
        });
        connect(&menu, &FileChoiceMenu::changed, this, [&changed](const QStringList &paths) {
            changed << paths;
        });
        menu.setFiles({none, drawing, turned, good, other});
        Q_EMIT menu.aboutToShow();
        entry(menu, FileChoice().saveText())->trigger();
        QCOMPARE(changed, QStringList{good});
        // one message for the click, a line for each refused file: a program's message bar shows one message at a time
        QCOMPARE(told.size(), 1);
        const QStringList lines = told.first().split(QLatin1Char('\n'));
        QVERIFY2(lines.size() == 4 && lines.at(0) == QStringLiteral("each-none.jpg was not changed: no 3D correction is kept for it, so there is nothing to save.")
                && lines.at(1).startsWith(QStringLiteral("each-drawing.png ")) && lines.at(2).startsWith(QStringLiteral("each-turned.jpg "))
                && lines.at(3).startsWith(QStringLiteral("each-other.bmp ")), qPrintable(told.first()));
        for (const QString &path : {turned, drawing, other}) {
            QVERIFY(Picture::setFileChoice(path, {}));
        }
        // no file of the list keeps a choice: the save is not offered
        menu.setFiles({none, drawing});
        QVERIFY(!entry(menu, FileChoice().saveText())->isEnabled());
        Q_EMIT menu.aboutToHide();
    }

    // Row 1316, continuation 8: every refusal the menu can give, each driven through the menu of Qt Widgets and of QML while it
    // stands open: the file's name and its own reason, the file and what is kept for it untouched.
    void everyRefusalThroughTheMenu_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("act");
        QTest::addColumn<QString>("reason");
        QTest::newRow("unreadable") << "ref-unreadable.jpg" << "unreadable" << "The original picture could not be read completely.";
        QTest::newRow("read-only file") << "ref-read-only.jpg" << "read-only" << "The file is read-only. Allow writing";
        QTest::newRow("read-only PNG") << "ref-read-only.png" << "read-only" << "The file is read-only. Allow writing";
        QTest::newRow("read-only folder") << "ref-folder.jpg" << "read-only folder" << "The temporary picture could not be written";
        QTest::newRow("link") << "ref-link.jpg" << "link" << "This is a link to the picture, not the picture itself.";
        QTest::newRow("signed PNG") << "ref-signed.png" << "signed" << "This PNG carries a digital signature";
        QTest::newRow("gone") << "ref-gone.jpg" << "gone" << "was not changed: the file is not there any more.";
        QTest::newRow("cleared") << "ref-cleared.jpg" << "cleared" << "it has no 3D correction to save any more";
    }

    void everyRefusalThroughTheMenu()
    {
        QFETCH(QString, name);
        QFETCH(QString, act);
        QFETCH(QString, reason);
        QVERIFY2(geteuid() != 0, "run this as an ordinary user: the superuser can read and write every file, and nothing would be proved");
        Picture::Options swap;
        swap.swapEyes = true;
        for (const bool qml : {false, true}) {
            QTemporaryDir folder(QDir::currentPath() + QStringLiteral("/refusals-XXXXXX"));
            const QString path = folder.filePath(name), target = folder.filePath(QStringLiteral("target.jpg"));
            const auto writable = qScopeGuard([&folder] {
                QFile::setPermissions(folder.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            });
            QVERIFY(writePicture(act == QLatin1String("link") ? target : path, barkPair(), 1));
            if (act == QLatin1String("link")) {
                QVERIFY(QFile::link(target, path));
            }
            if (act == QLatin1String("signed")) {
                // a dSIG chunk before IEND, its CRC computed by zlib's rule (PNG third edition, 5.5)
                QByteArray bytes = bytesOf(path), chunk = QByteArray("dSIG") + char(1);
                quint32 crc = 0xffffffffu;
                for (const char c : std::as_const(chunk)) {
                    crc ^= quint8(c);
                    for (int k = 0; k < 8; ++k) {
                        crc = crc & 1 ? 0xedb88320u ^ (crc >> 1) : crc >> 1;
                    }
                }
                crc ^= 0xffffffffu;
                chunk.prepend(QByteArray::fromHex("00000001"));
                for (int shift = 24; shift >= 0; shift -= 8) {
                    chunk.append(char(crc >> shift));
                }
                bytes.insert(bytes.size() - 12, chunk);
                QFile file(path);
                QVERIFY(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
            }
            QVERIFY(Picture::setFileChoice(path, swap));
            const QByteArray before = bytesOf(path);
            // what happens while the menu stands open
            const auto meanwhile = [&]() {
                if (act == QLatin1String("unreadable")) {
                    return QFile::setPermissions(path, QFile::Permissions());
                } else if (act == QLatin1String("read-only")) {
                    return QFile::setPermissions(path, QFile::ReadOwner | QFile::ReadGroup);
                } else if (act == QLatin1String("read-only folder")) {
                    return QFile::setPermissions(folder.path(), QFile::ReadOwner | QFile::ExeOwner);
                } else if (act == QLatin1String("gone")) {
                    return QFile::remove(path);
                } else if (act == QLatin1String("cleared")) {
                    return Picture::setFileChoice(path, {});
                }
                return true;
            };
            QStringList told, changed;
            const auto tell = [&told](const QString &message) {
                told << message;
            };
            const auto change = [&changed](const QStringList &paths) {
                changed << paths;
            };
            if (qml) {
                FileChoice list;
                connect(&list, &FileChoice::failed, this, tell);
                connect(&list, &FileChoice::changed, this, change);
                list.setSources({QUrl::fromLocalFile(path)});
                QVERIFY(list.saveEnabled());
                QVERIFY(meanwhile());
                list.save();
            } else {
                FileChoiceMenu menu;
                connect(&menu, &FileChoiceMenu::failed, this, tell);
                connect(&menu, &FileChoiceMenu::changed, this, change);
                menu.setFiles({path});
                Q_EMIT menu.aboutToShow();
                QAction *save = entry(menu, FileChoice().saveText());
                QVERIFY(save->isEnabled());
                QVERIFY(meanwhile());
                save->trigger();
            }
            QVERIFY2(told.size() == 1 && told.first().startsWith(name + QLatin1Char(' ')) && told.first().contains(reason),
                qPrintable(QStringLiteral("told: ") + told.join(QLatin1Char('\n'))));
            QVERIFY2(!told.first().contains(folder.path()), "the sentence holds the file's path");
            QVERIFY(changed.isEmpty());
            QCOMPARE(Picture::hasFileChoice(path), act != QLatin1String("cleared"));
            if (act == QLatin1String("unreadable")) {
                QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
            }
            if (act != QLatin1String("gone")) {
                QVERIFY2(bytesOf(path) == before, "the file was changed");
            }
            QVERIFY(Picture::setFileChoice(path, {}));
        }
    }

    // Row 1316, continuation 9: the act's one message stands any file name. A long name is shortened in the middle, a name with
    // markup or a line break stays one line of plain text, wherever the file stands in the list, and the other files' lines are
    // whole. A label takes a text for rich text by its first line (Qt::mightBeRichText()) and is as wide as its longest word.
    void anyFileNameInTheMessage_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("shown"); // word joiners left out
        const QString wide(220, QLatin1Char('W')), accents = QStringLiteral("e\u0301").repeated(60);
        QTest::newRow("long") << wide + QStringLiteral(".bmp") << wide.first(24) + QChar(0x2026) + wide.first(11) + QStringLiteral(".bmp");
        QTest::newRow("long, two code points a character") << accents + QStringLiteral(".bmp")
            << accents.first(48) + QChar(0x2026) + accents.first(22) + QStringLiteral(".bmp");
        QTest::newRow("forty") << QString(36, QLatin1Char('m')) + QStringLiteral(".bmp") << QString(36, QLatin1Char('m')) + QStringLiteral(".bmp");
        QTest::newRow("a tag") << QStringLiteral("a <b>scan<b> &amp;.bmp") << QStringLiteral("a <b>scan<b> &amp;.bmp");
        QTest::newRow("a tag first") << QStringLiteral("<img>.bmp") << QStringLiteral("<img>.bmp");
        QTest::newRow("an entity") << QStringLiteral("x &lt;.bmp") << QStringLiteral("x &lt;.bmp");
        QTest::newRow("a line break") << QStringLiteral("new\nline.bmp") << QStringLiteral("new line.bmp");
    }

    void anyFileNameInTheMessage()
    {
        QFETCH(QString, name);
        QFETCH(QString, shown);
        QTemporaryDir folder(QDir::currentPath() + QStringLiteral("/names-XXXXXX"));
        const QString odd = folder.filePath(name), first = folder.filePath(QStringLiteral("first.bmp")), last = folder.filePath(QStringLiteral("last.bmp"));
        for (const QString &path : {odd, first, last}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("BM no picture") > 0);
        }
        // the store names a file on a line of its own: a name with a line break is refused where the choice is made
        const bool line = name.contains(QLatin1Char('\n'));
        Picture::Options swap;
        swap.swapEyes = true;
        QVERIFY(Picture::setFileChoice(first, swap) && Picture::setFileChoice(last, swap) && (line || Picture::setFileChoice(odd, swap)));
        for (const bool qml : {false, true}) {
            for (const int place : {0, 1, 2}) {
                QStringList files{first, last};
                files.insert(place, odd);
                Face face(qml, files);
                if (line) {
                    const StoreLocked locked;
                    face.sideBySide();
                } else {
                    face.save();
                }
                QCOMPARE(face.told.size(), 1);
                const QString message = face.told.first();
                const QStringList lines = message.split(QLatin1Char('\n'));
                QVERIFY2(lines.size() == 3, qPrintable(message));
                QVERIFY2(!Qt::mightBeRichText(message), qPrintable(message));
                QString said = lines.at(place);
                said.remove(QChar(0x2060));
                QVERIFY2(said.startsWith(shown + (line ? QLatin1String(": ") : QLatin1String(" was not changed"))), qPrintable(said));
                for (int other = 0; other < 3; ++other) {
                    QVERIFY(other == place || lines.at(other).startsWith(QLatin1String("first.bmp")) || lines.at(other).startsWith(QLatin1String("last.bmp")));
                }
                if (line) {
                    QVERIFY2(said.contains(QStringLiteral("holds a line break. Rename it, then choose again.")), qPrintable(said));
                }
                QVERIFY2(!message.contains(folder.path()) && !message.contains(QStringLiteral("stereo-policy")), qPrintable(message));
            }
        }
        for (const QString &path : {first, last, odd}) {
            Picture::setFileChoice(path, {});
        }
    }

    // One file selected by two names, a picture and a link to it, or one path twice, is asked and told of once in an act
    void oneFileByTwoNames_data()
    {
        QTest::addColumn<QStringList>("names");
        QTest::addColumn<bool>("saved");
        const QString target = QStringLiteral("target.jpg"), link = QStringLiteral("link.jpg"), other = QStringLiteral("other-link.jpg");
        QTest::newRow("the picture, then its link") << QStringList{target, link} << true;
        QTest::newRow("the link, then its picture") << QStringList{link, target} << true;
        QTest::newRow("one path twice") << QStringList{target, target} << true;
        QTest::newRow("two links, the picture not selected") << QStringList{link, other} << false;
    }

    void oneFileByTwoNames()
    {
        QFETCH(QStringList, names);
        QFETCH(bool, saved);
        for (const bool qml : {false, true}) {
            QTemporaryDir folder(QDir::currentPath() + QStringLiteral("/twice-XXXXXX"));
            const QString target = folder.filePath(QStringLiteral("target.jpg"));
            QVERIFY(writePicture(target, barkPair(), 1));
            QVERIFY(QFile::link(target, folder.filePath(QStringLiteral("link.jpg"))) && QFile::link(target, folder.filePath(QStringLiteral("other-link.jpg"))));
            QStringList files;
            for (const QString &name : names) {
                files << folder.filePath(name);
            }
            QStringList unique = files;
            unique.removeDuplicates();
            Face face(qml, files);
            face.swap();
            QVERIFY2(face.told.isEmpty() && Picture::fileChoice(target).swapEyes, qPrintable(face.toldAll()));
            // the program shows every selected name again: their thumbnails are of one file
            QCOMPARE(QSet<QString>(face.changed.cbegin(), face.changed.cend()), QSet<QString>(unique.cbegin(), unique.cend()));
            QCOMPARE(face.changed.size(), unique.size());
            face.changed.clear();
            const QByteArray before = bytesOf(target);
            face.save();
            if (saved) {
                QVERIFY2(face.told.isEmpty(), qPrintable(face.toldAll()));
                QCOMPARE(face.changed.size(), unique.size());
                QVERIFY(bytesOf(target) != before && !Picture::hasFileChoice(target));
            } else {
                QVERIFY2(face.told.size() == 1 && !face.told.first().contains(QLatin1Char('\n')) && face.told.first().startsWith(names.first() + QLatin1Char(' '))
                        && face.told.first().contains(QStringLiteral("This is a link to the picture")), qPrintable(face.toldAll()));
                QVERIFY(bytesOf(target) == before && Picture::fileChoice(target).swapEyes);
            }
            QVERIFY(QFileInfo(folder.filePath(QStringLiteral("link.jpg"))).isSymLink());
            QVERIFY(Picture::setFileChoice(target, {}));
        }
    }

    // A save that writes the file and cannot remove what was kept for it says so, and what it tells the person to do ends it
    void aKeptChoiceThatStays()
    {
        QVERIFY2(geteuid() != 0, "run this as an ordinary user: the superuser can write into every folder");
        for (const bool qml : {false, true}) {
            const QString path = m_dir.filePath(QStringLiteral("stays-%1.jpg").arg(qml));
            QVERIFY(writePicture(path, barkPair(), 1));
            Picture::Options swap;
            swap.swapEyes = true;
            QVERIFY(Picture::setFileChoice(path, swap));
            const QImage left = Picture::load(path, {}, OutputMode::Stereo).left;
            const QByteArray before = bytesOf(path);
            Face face(qml, {path});
            {
                const StoreLocked locked;
                face.save();
            }
            QVERIFY(bytesOf(path) != before);
            QCOMPARE(face.changed, QStringList{path});
            QVERIFY2(face.told.size() == 1 && face.told.first().startsWith(QFileInfo(path).fileName() + QStringLiteral(": The file carries the correction now"))
                    && face.told.first().contains(QStringLiteral("could not be removed: Permission denied. ")), qPrintable(face.toldAll()));
            // it is as the sentence says: the kept swap is applied over the file's own
            QVERIFY(Picture::fileChoice(path).swapEyes);
            QVERIFY(Picture::load(path, {}, OutputMode::Stereo).left != left);
            // and the way out it names
            face.automatic();
            face.swap();
            QCOMPARE(face.told.size(), 1);
            QVERIFY(!Picture::hasFileChoice(path));
            QCOMPARE(Picture::load(path, {}, OutputMode::Stereo).left, left);
        }
    }

    // Outside the save too, a click that changes nothing says why (row 1316, continuation 9); one that finds things as the
    // person asked for them already stays silent
    void noClickWithoutAnAnswer()
    {
        for (const bool qml : {false, true}) {
            const QString path = m_dir.filePath(QStringLiteral("answer-%1.jpg").arg(qml)), name = QFileInfo(path).fileName();
            QVERIFY(writePicture(path, barkPair(), 1));
            Picture::Options flat, packing, swapped;
            flat.view = Picture::View::Mono;
            packing.inputLayout = Picture::Layout::SideBySide;
            swapped.swapEyes = true;
            {
                Face face(qml, {path});
                QVERIFY(Picture::setFileChoice(path, flat)); // by another program, while the menu stands open
                face.swap();
                QVERIFY2(face.told.size() == 1 && face.told.first().startsWith(QStringLiteral("The eyes of %1 were not swapped: it is set to \"Not 3D\".").arg(name)),
                    qPrintable(face.toldAll()));
                QVERIFY(face.changed.isEmpty() && !Picture::fileChoice(path).swapEyes);
                QVERIFY(Picture::setFileChoice(path, {}));
            }
            {
                Face face(qml, {path});
                QVERIFY(Picture::setFileChoice(path, swapped));
                face.swap();
                QVERIFY2(face.told.isEmpty() && Picture::fileChoice(path).swapEyes, qPrintable(face.toldAll()));
            }
            QVERIFY(Picture::setFileChoice(path, packing));
            {
                Face face(qml, {path});
                QVERIFY(Picture::setFileChoice(path, {}));
                face.half();
                QVERIFY2(face.told.size() == 1 && face.told.first().startsWith(QStringLiteral("The size of the views was not changed for %1. It can be chosen only").arg(name)),
                    qPrintable(face.toldAll()));
                QVERIFY(face.changed.isEmpty());
            }
            QVERIFY(Picture::setFileChoice(path, packing));
            {
                Face face(qml, {path});
                QVERIFY(QFile::remove(path));
                face.half();
                QCOMPARE(face.told, QStringList{QStringLiteral("The size of the views was not changed for %1: the file is not there any more.").arg(name)});
            }
        }
    }

    // The store that cannot be written is told of by every act that writes it, each file named; and so is each of several
    // files whose choice another program cleared
    void eachOfSeveralIsTold()
    {
        QVERIFY2(geteuid() != 0, "run this as an ordinary user: the superuser can write into every folder");
        for (const bool qml : {false, true}) {
            QStringList files;
            Picture::Options packing;
            packing.inputLayout = Picture::Layout::SideBySide;
            for (const char *name : {"several-a.jpg", "several-b.jpg"}) {
                files << m_dir.filePath(QString::fromLatin1(name));
                QVERIFY(writePicture(files.last(), barkPair(), 1) && Picture::setFileChoice(files.last(), packing));
            }
            const auto both = [](const Face &face, const QString &reason) {
                const QStringList lines = face.told.value(0).split(QLatin1Char('\n'));
                return face.told.size() == 1 && lines.size() == 2 && lines.first().startsWith(QLatin1String("several-a.jpg")) && lines.last().startsWith(QLatin1String("several-b.jpg"))
                    && lines.first().contains(reason) && lines.last().contains(reason) && face.changed.isEmpty();
            };
            {
                Face face(qml, files);
                {
                    const StoreLocked locked;
                    face.half();
                }
                QVERIFY2(both(face, QStringLiteral("The choice for this file cannot be kept: Permission denied.")), qPrintable(face.toldAll()));
                QCOMPARE(Picture::fileViewSize(files.first()), Picture::ViewSize::Full);
            }
            {
                Face face(qml, files);
                {
                    const StoreLocked locked;
                    face.swap();
                }
                QVERIFY2(both(face, QStringLiteral("The choice for this file cannot be kept: Permission denied.")), qPrintable(face.toldAll()));
                QVERIFY(!Picture::fileChoice(files.first()).swapEyes);
            }
            {
                Face face(qml, files);
                for (const QString &file : std::as_const(files)) {
                    QVERIFY(Picture::setFileChoice(file, {}));
                }
                face.save();
                QVERIFY2(both(face, QStringLiteral("it has no 3D correction to save any more")), qPrintable(face.toldAll()));
            }
        }
    }

    // API 1.26.6 begins
    // Pictures and videos selected together (row 1316): the list is the first file's kind, and each file gets the act as what
    // it is, or is named with the reason; what the program shows flat and has no list for is named by every act but the one
    // that asks for what it has already (a swap taken back, "Automatic")
    void picturesAndVideosTogether()
    {
        const QString pair = m_dir.filePath(QStringLiteral("mixed-pair.jpg")), video = m_dir.filePath(QStringLiteral("mixed-film.mkv")),
                      flat = m_dir.filePath(QStringLiteral("mixed-flat.mkv"));
        QVERIFY(writePicture(pair, barkPair(), 1));
        for (const QString &path : {video, flat}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(QByteArray::fromHex("1a45dfa3") + QByteArray(200, 'v')) > 0);
        }
        for (const bool videoFirst : {false, true}) {
            FileChoiceMenu menu;
            QStringList told;
            connect(&menu, &FileChoiceMenu::failed, this, [&told](const QString &message) {
                told << message.split(QLatin1Char('\n'));
            });
            const auto open = [&] {
                told.clear();
                menu.setFiles(videoFirst ? QStringList{video, pair} : QStringList{pair, video}, videoFirst ? FileChoiceMenu::Content::Video : FileChoiceMenu::Content::Picture,
                    {pair, video}, {videoFirst ? pair : video}, {flat});
                Q_EMIT menu.aboutToShow();
            };
            const QString flatSaid = QStringLiteral("mixed-flat.mkv was not changed: it is shown flat here.");
            open();
            entry(menu, QStringLiteral("Top and bottom, left eye first"))->trigger();
            QCOMPARE(Picture::fileChoice(pair).inputLayout, Picture::Layout::TopAndBottom);
            QCOMPARE(Picture::fileChoice(video).inputLayout, Picture::Layout::TopAndBottom);
            QVERIFY2(told.size() == 1 && told.first().startsWith(flatSaid), qPrintable(told.join(QLatin1Char('\n'))));
            QVERIFY(!Picture::hasFileChoice(flat));
            open();
            menu.swapEyesAction()->trigger();
            QVERIFY(Picture::fileChoice(pair).swapEyes && Picture::fileChoice(video).swapEyes);
            QVERIFY2(told.size() == 1 && told.first().startsWith(flatSaid), qPrintable(told.join(QLatin1Char('\n'))));
            told.clear();
            menu.swapEyesAction()->trigger();
            QVERIFY2(told.isEmpty() && !Picture::fileChoice(pair).swapEyes, qPrintable(told.join(QLatin1Char('\n'))));
            open();
            entry(menu, QStringLiteral("Automatic"))->trigger();
            QVERIFY2(told.isEmpty() && !Picture::hasFileChoice(pair) && !Picture::hasFileChoice(video), qPrintable(told.join(QLatin1Char('\n'))));
            // a packing only a video has
            open();
            QAction *frames = nullptr;
            const QList<QAction *> all = menu.findChildren<QAction *>();
            for (QAction *action : all) {
                if (!frames && action->text().startsWith(QLatin1String("Frames in turn"))) {
                    frames = action;
                }
            }
            QVERIFY(frames);
            QCOMPARE(frames->isVisible(), videoFirst);
            if (videoFirst) {
                frames->trigger();
                QVERIFY(Picture::hasFileChoice(video) && !Picture::hasFileChoice(pair));
                QVERIFY2(told.size() == 2 && told.first().startsWith(QStringLiteral("mixed-pair.jpg was not changed: this arrangement of the views is for videos only"))
                        && told.last().startsWith(flatSaid), qPrintable(told.join(QLatin1Char('\n'))));
            }
            // the size of the views and the save
            Picture::Options packing;
            packing.inputLayout = Picture::Layout::SideBySide;
            QVERIFY(Picture::setFileChoice(pair, packing) && Picture::setFileChoice(video, packing));
            if (!videoFirst) {
                open();
                entry(menu, FileChoice().halfViewsText())->trigger();
                QCOMPARE(Picture::fileViewSize(pair), Picture::ViewSize::Half);
                QVERIFY2(told.size() == 2 && told.first().startsWith(QStringLiteral("The size of the views was not changed for mixed-film.mkv.")) && told.last().startsWith(flatSaid),
                    qPrintable(told.join(QLatin1Char('\n'))));
                QVERIFY(Picture::setFileViewSize(pair, Picture::ViewSize::Full));
            }
            open();
            entry(menu, FileChoice().saveText())->trigger();
            QVERIFY2(told.size() == 2 && told.first().startsWith(QStringLiteral("mixed-film.mkv was not changed and its correction is kept: A correction can be saved into pictures only"))
                    && told.last().startsWith(flatSaid),
                qPrintable(told.join(QLatin1Char('\n'))));
            QVERIFY(!Picture::hasFileChoice(pair) && Picture::hasFileChoice(video));
            QVERIFY(Picture::setFileChoice(video, {}) && writePicture(pair, barkPair(), 1));
        }
    }

    // One rule for every act (row 1316, continuation 10): of a selection of a pair, a flat picture, a file that cannot be judged
    // and a video the program left out of the list, each gets the act or is told of in the one message, by the program's word
    // for the files (Dolphin's) and by one word for the list. The row of an act alone fails when that act leaves one out.
    void everyActAnswersForEveryFile_data()
    {
        QTest::addColumn<QString>("act");
        QTest::addColumn<bool>("word"); // the program's word per file
        for (const char *act : {"packing", "not 3D", "swap", "size", "save"}) {
            QTest::addRow("%s, the program's word", act) << act << true;
            QTest::addRow("%s, the layer's verdict", act) << act << false;
        }
    }

    void everyActAnswersForEveryFile()
    {
        QFETCH(QString, act);
        QFETCH(bool, word);
        const auto at = [this](const char *name) { return m_dir.filePath(QString::fromLatin1(name)); };
        const QString pair = at("every-pair.jpg"), flat = at("every-flat.jpg"), damaged = at("every-damaged.jpg"), film = at("every-film.mkv"), plain = at("every-plain.jpg");
        QVERIFY(writePicture(pair, barkPair(), 1) && writePicture(plain, barkPair(), 1) && writePicture(damaged, barkPair(), 1) && QFile::resize(damaged, 300));
        QVERIFY(writePicture(flat, QImage(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png")), 1));
        {
            QFile file(film);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(QByteArray::fromHex("1a45dfa3") + QByteArray(200, 'v')) > 0);
        }
        const QStringList all{pair, flat, damaged, plain, film};
        const auto forget = [&all] {
            for (const QString &path : all) {
                Picture::setFileChoice(path, {});
            }
        };
        const auto forgotten = qScopeGuard(forget);
        forget();
        Picture::Options packing, swapped;
        packing.inputLayout = Picture::Layout::SideBySide;
        swapped.swapEyes = true;
        if (act == QLatin1String("size") || act == QLatin1String("save")) {
            QVERIFY(Picture::setFileChoice(pair, packing) && Picture::setFileChoice(damaged, act == QLatin1String("size") ? packing : swapped));
        }
        FileChoiceMenu menu;
        QStringList told, changed;
        connect(&menu, &FileChoiceMenu::failed, this, [&told](const QString &message) {
            told << message;
        });
        connect(&menu, &FileChoiceMenu::changed, this, [&changed](const QStringList &paths) {
            changed << paths;
        });
        menu.setFiles({pair, flat, damaged, plain}, FileChoiceMenu::Content::Picture, {pair, plain}, {}, {film});
        if (!word) {
            menu.setShownAsPair(true);
        }
        Q_EMIT menu.aboutToShow();
        const QString leftOut = QStringLiteral("every-film.mkv was not changed: it is shown flat here. If it holds two views, open it in a picture viewer or video player and choose there how they are arranged."),
                      eyes = QStringLiteral("The eyes of %1 were not swapped: it is shown flat here. If it holds two views, choose in \"3D Input Format\" how they are arranged, then swap them."),
                      size = QStringLiteral("The size of the views was not changed for %1. It can be chosen only for a picture without a 3D mark that is set to side by side or top and bottom in \"3D Input Format\"."),
                      unread = QStringLiteral("The picture could not be read: Unable to read image data. The file may be damaged.");
        QStringList expected;
        if (act == QLatin1String("packing") || act == QLatin1String("not 3D")) {
            entry(menu, act == QLatin1String("packing") ? QStringLiteral("Side by side, left eye first") : QStringLiteral("Not 3D"))->trigger();
            QCOMPARE(changed, QStringList({pair, flat, damaged, plain}));
            expected << leftOut;
        } else if (act == QLatin1String("swap")) {
            menu.swapEyesAction()->trigger();
            QCOMPARE(changed, QStringList({pair, plain}));
            expected << eyes.arg(QStringLiteral("every-flat.jpg"))
                     << (word ? eyes.arg(QStringLiteral("every-damaged.jpg"))
                              : QStringLiteral("The eyes of every-damaged.jpg were not swapped: among several files, this program cannot tell whether it is shown in 3D. Swap them with only this file selected. (%1)").arg(unread))
                     << leftOut;
        } else if (act == QLatin1String("size")) {
            entry(menu, FileChoice().halfViewsText())->trigger();
            QCOMPARE(changed, QStringList{Picture::fileViewSize(pair) == Picture::ViewSize::Half ? pair : QString()});
            expected << size.arg(QStringLiteral("every-flat.jpg")) << QStringLiteral("every-damaged.jpg: ") + unread << size.arg(QStringLiteral("every-plain.jpg")) << leftOut;
        } else {
            entry(menu, FileChoice().saveText())->trigger();
            QCOMPARE(changed, QStringList{pair});
            expected << QStringLiteral("every-flat.jpg: The picture is not shown in 3D, so there is no 3D correction to write into it. If it holds two views, choose in \"3D Input Format\" how they are arranged, then save again.")
                     << QStringLiteral("every-damaged.jpg was not changed and its correction is kept: ") + unread
                     << QStringLiteral("every-plain.jpg was not changed: no 3D correction is kept for it, so there is nothing to save.") << leftOut;
        }
        QCOMPARE(told.size(), 1);
        QCOMPARE(told.first().split(QLatin1Char('\n')), expected);
        QVERIFY(!Picture::hasFileChoice(film));
        // what is as the person asked for it already needs no word: the swap again on the list as another program left it
        if (act == QLatin1String("swap")) {
            for (const QString &path : {flat, damaged, film}) {
                QVERIFY(Picture::setFileChoice(path, swapped));
            }
            QVERIFY(Picture::setFileChoice(pair, {}));
            menu.setFiles({pair, flat, damaged, plain}, FileChoiceMenu::Content::Picture, {pair, plain}, {}, {film});
            told.clear();
            menu.swapEyesAction()->trigger();
            QVERIFY2(told.isEmpty() && Picture::fileChoice(pair).swapEyes, qPrintable(told.join(QLatin1Char('\n'))));
        }
    }

    // What is as the person asked for it already, and one file selected alone, keep the silence they have (row 1316)
    void noWordWhereNothingIsOwed()
    {
        const QString one = m_dir.filePath(QStringLiteral("owed-1.jpg")), two = m_dir.filePath(QStringLiteral("owed-2.jpg")), flat = m_dir.filePath(QStringLiteral("owed-flat.jpg"));
        QVERIFY(writePicture(one, barkPair(), 1) && writePicture(two, barkPair(), 1));
        QVERIFY(writePicture(flat, QImage(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png")), 1));
        Picture::Options packing;
        packing.inputLayout = Picture::Layout::SideBySide;
        for (const QString &path : {one, two}) {
            QVERIFY(Picture::setFileChoice(path, packing) && Picture::setFileViewSize(path, path == one ? Picture::ViewSize::Full : Picture::ViewSize::Half));
        }
        Face face(false, {one, two});
        face.half();
        QVERIFY2(face.told.isEmpty() && face.changed == QStringList{one}, qPrintable(face.toldAll()));
        FileChoice alone;
        QStringList told;
        connect(&alone, &FileChoice::failed, this, [&told](const QString &message) {
            told << message;
        });
        alone.setSources({QUrl::fromLocalFile(flat)});
        alone.setShownAsPair(false);
        alone.setSwapEyes(true);
        alone.save();
        QVERIFY2(told.isEmpty() && !Picture::hasFileChoice(flat), qPrintable(told.join(QLatin1Char('\n'))));
        QVERIFY(Picture::setFileChoice(one, {}) && Picture::setFileChoice(two, {}));
    }

    // The files left out are counted with the others: six are all named, of seven the first five and the number of the rest
    void theFilesLeftOutAreCounted()
    {
        const QString pair = m_dir.filePath(QStringLiteral("count-pair.jpg"));
        QVERIFY(writePicture(pair, barkPair(), 1));
        for (const int out : {6, 7}) {
            QStringList left;
            for (int n = 0; n < out; ++n) {
                left << m_dir.filePath(QStringLiteral("count-%1.mkv").arg(n));
                QFile file(left.last());
                QVERIFY(file.open(QIODevice::WriteOnly) && file.write("film") > 0);
            }
            FileChoiceMenu menu;
            QStringList told;
            connect(&menu, &FileChoiceMenu::failed, this, [&told](const QString &message) {
                told << message;
            });
            menu.setFiles({pair}, FileChoiceMenu::Content::Picture, {pair}, {}, left);
            menu.swapEyesAction()->trigger();
            QVERIFY(Picture::fileChoice(pair).swapEyes);
            QCOMPARE(told.size(), 1);
            const QStringList lines = told.first().split(QLatin1Char('\n'));
            QCOMPARE(lines.size(), 6);
            QVERIFY2(lines.first().startsWith(QStringLiteral("count-0.mkv was not changed: it is shown flat here.")), qPrintable(told.first()));
            QCOMPARE(lines.last().startsWith(QStringLiteral("2 more files were not changed either.")), out == 7);
            QCOMPARE(lines.last().startsWith(QStringLiteral("count-5.mkv was not changed")), out == 6);
            QVERIFY(Picture::setFileChoice(pair, {}));
        }
    }

    // A file taken away between the menu and the click (row 1316, continuation 11): every act names it with that reason, in the
    // act's own words, by the program's word for the files and by the layer's verdict, never as changed and never as flat;
    // the file beside it gets the act. In the list, a pair and a flat picture; left out of it, a flat one and a flat one that
    // is there; and one file selected alone.
    void aFileThatIsGoneIsNamed_data()
    {
        QTest::addColumn<QString>("act");
        QTest::addColumn<bool>("word"); // the program's word per file
        for (const char *act : {"packing", "not 3D", "automatic", "swap", "swap back", "size", "save"}) {
            QTest::addRow("%s, the program's word", act) << act << true;
            QTest::addRow("%s, the layer's verdict", act) << act << false;
        }
    }
    void aFileThatIsGoneIsNamed()
    {
        QFETCH(QString, act);
        QFETCH(bool, word);
        const auto at = [this](const char *name) { return m_dir.filePath(QString::fromLatin1(name)); };
        const QString pair = at("gone-not.jpg"), gonePair = at("gone-pair.jpg"), goneFlat = at("gone-flat.jpg"), goneOut = at("gone-out.jpg"), out = at("gone-not-out.jpg");
        const QImage drawing(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png"));
        Picture::Options packing, swapped;
        packing.inputLayout = Picture::Layout::SideBySide;
        swapped.swapEyes = true;
        const auto click = [&](FileChoiceMenu &menu) {
            if (act == QLatin1String("swap") || act == QLatin1String("swap back")) {
                menu.swapEyesAction()->trigger();
            } else {
                entry(menu, act == QLatin1String("packing") ? QStringLiteral("Side by side, left eye first") : act == QLatin1String("not 3D") ? QStringLiteral("Not 3D")
                        : act == QLatin1String("automatic") ? QStringLiteral("Automatic") : act == QLatin1String("size") ? FileChoice().halfViewsText() : FileChoice().saveText())->trigger();
            }
        };
        const QString said = (act.startsWith(QLatin1String("swap")) ? QStringLiteral("The eyes of %1 were not swapped") : act == QLatin1String("size") ? QStringLiteral("The size of the views was not changed for %1")
                                                                                                                                 : QStringLiteral("%1 was not changed"))
            + QStringLiteral(": the file is not there any more.");
        for (const bool alone : {false, true}) {
            QVERIFY(writePicture(pair, barkPair(), 1) && writePicture(gonePair, barkPair(), 1) && writePicture(goneFlat, drawing, 1) && writePicture(goneOut, drawing, 1) && writePicture(out, drawing, 1));
            for (const QString &path : {pair, gonePair, goneFlat}) {
                if (act == QLatin1String("automatic") || act == QLatin1String("size") || act == QLatin1String("save")) {
                    QVERIFY(Picture::setFileChoice(path, packing) && Picture::setFileViewSize(path, Picture::ViewSize::Full));
                } else if (act == QLatin1String("swap back")) {
                    QVERIFY(Picture::setFileChoice(path, swapped));
                }
            }
            FileChoiceMenu menu;
            QStringList told, changed;
            connect(&menu, &FileChoiceMenu::failed, this, [&told](const QString &message) {
                told << message;
            });
            connect(&menu, &FileChoiceMenu::changed, this, [&changed](const QStringList &paths) {
                changed << paths;
            });
            const QStringList list = alone ? QStringList{gonePair} : QStringList{gonePair, pair, goneFlat};
            menu.setFiles(list, FileChoiceMenu::Content::Picture, {pair, gonePair}, {}, alone ? QStringList() : QStringList{goneOut, out});
            if (!word) {
                menu.setShownAsPair(true);
            }
            Q_EMIT menu.aboutToShow();
            QVERIFY(QFile::remove(gonePair) && QFile::remove(goneFlat) && QFile::remove(goneOut));
            click(menu);
            QCOMPARE(told.size(), 1);
            QStringList expected{said.arg(QStringLiteral("gone-pair.jpg"))};
            if (!alone) {
                expected << said.arg(QStringLiteral("gone-flat.jpg")) << said.arg(QStringLiteral("gone-out.jpg"));
                if (act != QLatin1String("automatic") && act != QLatin1String("swap back")) {
                    expected << QStringLiteral("gone-not-out.jpg was not changed: it is shown flat here. If it holds two views, open it in a picture viewer or video player and choose there how they are arranged.");
                }
            }
            QCOMPARE(told.first().split(QLatin1Char('\n')), expected);
            QCOMPARE(changed, alone ? QStringList() : QStringList{pair});
            for (const QString &path : {pair, out}) {
                QVERIFY(Picture::setFileChoice(path, {}));
            }
        }
    }

    // A damaged picture for which nothing is kept, at the save by the layer's verdict: it cannot be judged, so it is not told
    // that it is shown flat (row 1316, continuation 11)
    void aDamagedPictureWithNothingKeptIsNotCalledFlat()
    {
        const QString pair = m_dir.filePath(QStringLiteral("cut-pair.jpg")), damaged = m_dir.filePath(QStringLiteral("cut-short.jpg"));
        QVERIFY(writePicture(pair, barkPair(), 1) && writePicture(damaged, barkPair(), 1) && QFile::resize(damaged, 300));
        Picture::Options packing;
        packing.inputLayout = Picture::Layout::SideBySide;
        QVERIFY(Picture::setFileChoice(pair, packing));
        Face face(false, {pair, damaged});
        face.m_menu.setShownAsPair(true);
        face.save();
        QCOMPARE(face.changed, QStringList{pair});
        QCOMPARE(face.told, QStringList{QStringLiteral("cut-short.jpg was not changed: no 3D correction is kept for it, so there is nothing to save.")});
    }

    // A file of the list that the program left out under another name, a link to it, got the act and is not told of (row 1316,
    // continuation 11)
    void aFileLeftOutByAnotherNameIsListed()
    {
        const QString pair = m_dir.filePath(QStringLiteral("named-pair.jpg")), link = m_dir.filePath(QStringLiteral("named-link.jpg"));
        QVERIFY(writePicture(pair, barkPair(), 1) && QFile::link(pair, link));
        FileChoiceMenu menu;
        QStringList told, changed;
        connect(&menu, &FileChoiceMenu::failed, this, [&told](const QString &message) {
            told << message;
        });
        connect(&menu, &FileChoiceMenu::changed, this, [&changed](const QStringList &paths) {
            changed << paths;
        });
        menu.setFiles({pair}, FileChoiceMenu::Content::Picture, {pair}, {}, {link});
        entry(menu, QStringLiteral("Side by side, left eye first"))->trigger();
        QCOMPARE(changed, QStringList{pair});
        QVERIFY2(told.isEmpty(), qPrintable(told.join(QLatin1Char('\n'))));
        // what is kept is now as a packing asks, which would hide a second answer; the save asks nothing of that kind
        changed.clear();
        Q_EMIT menu.aboutToShow();
        entry(menu, QStringLiteral("Save the correction into the file"))->trigger();
        QCOMPARE(changed, QStringList{pair});
        QVERIFY2(told.isEmpty(), qPrintable(told.join(QLatin1Char('\n'))));
        QVERIFY(!Picture::hasFileChoice(pair));
    }
    // API 1.26.6 ends

    // What the refusal of a picture stored turned tells the person to do gives a file that is saved
    void theUprightCopyIsSaved()
    {
        const QString path = m_dir.filePath(QStringLiteral("upright-later.jpg"));
        Picture::Options packing;
        packing.inputLayout = Picture::Layout::SideBySide;
        QVERIFY(writePicture(path, barkPair(), 3) && Picture::setFileChoice(path, packing));
        const Picture shown = Picture::load(path, {}, OutputMode::Stereo);
        QVERIFY(!Picture::saveFileChoice(path).success);
        QImageReader reader(path);
        reader.setAutoTransform(true); // as a picture editor opens it
        QVERIFY(reader.read().save(path, "JPEG", 92));
        const Picture::SaveResult saved = Picture::saveFileChoice(path);
        QVERIFY2(saved.success, qPrintable(saved.error));
        const Picture after = Picture::load(path, {}, OutputMode::Stereo);
        QVERIFY(after.isStereo() && after.source == Picture::Source::FileMark && after.left.size() == shown.left.size());
        const QImage a = after.left.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8),
                     b = shown.left.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                QVERIFY(qAbs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y))) < 12);
            }
        }
    }

    // One act, one message (row 1316, continuation 8), whatever the act: a program's message bar holds one message, so a
    // message for each file showed the last file's alone. More than six are shortened, and the rest is counted.
    void oneMessageForEachAct_data()
    {
        QTest::addColumn<QString>("act");
        QTest::addColumn<int>("files");
        QTest::addColumn<int>("lines");
        for (const char *act : {"save", "swap", "choose"}) {
            QTest::addRow("%s, three", act) << act << 3 << 3;
            QTest::addRow("%s, six", act) << act << 6 << 6;
            QTest::addRow("%s, nine", act) << act << 9 << 6;
        }
    }

    void oneMessageForEachAct()
    {
        QFETCH(QString, act);
        QFETCH(int, files);
        QFETCH(int, lines);
        Picture::Options swap;
        swap.swapEyes = true;
        QStringList paths;
        for (int n = 0; n < files; ++n) {
            // a format no mark goes into for the save, a file the layer cannot judge for the swap
            const QString path = m_dir.filePath(QStringLiteral("act-%1.bmp").arg(n));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("BM no picture") > 0);
            paths.append(path);
        }
        const QString good = m_dir.filePath(QStringLiteral("act-good.jpg"));
        QVERIFY(writePicture(good, barkPair(), 1));
        paths.insert(1, good);
        if (act == QLatin1String("save")) {
            for (const QString &path : std::as_const(paths)) {
                QVERIFY(Picture::setFileChoice(path, swap));
            }
        }
        FileChoiceMenu menu;
        QStringList told, order;
        connect(&menu, &FileChoiceMenu::failed, this, [&](const QString &message) {
            told << message;
            order << QStringLiteral("failed");
        });
        connect(&menu, &FileChoiceMenu::changed, this, [&](const QStringList &) {
            order << QStringLiteral("changed");
        });
        menu.setFiles(paths);
        Q_EMIT menu.aboutToShow();
        const QByteArray state = qgetenv("XDG_STATE_HOME");
        const auto back = qScopeGuard([&state] {
            qputenv("XDG_STATE_HOME", state);
        });
        if (act == QLatin1String("save")) {
            entry(menu, FileChoice().saveText())->trigger();
        } else if (act == QLatin1String("swap")) {
            menu.swapEyesAction()->trigger();
        } else {
            // a store that cannot be written: a file stands where its folder would be
            const QString file = m_dir.filePath(QStringLiteral("no-folder"));
            QFile blocked(file);
            QVERIFY(blocked.open(QIODevice::WriteOnly));
            qputenv("XDG_STATE_HOME", QFile::encodeName(file));
            entry(menu, QStringLiteral("Not 3D"))->trigger();
        }
        QCOMPARE(told.size(), 1);
        const int refused = act == QLatin1String("choose") ? files + 1 : files;
        // the rest is said from two files on: one more file takes the line that would say so, so six are all named
        QVERIFY2(!told.first().contains(QStringLiteral("1 more file")), qPrintable(told.first()));
        QCOMPARE(told.first().contains(QStringLiteral("more files")), refused > 6);
        const QStringList told1 = told.first().split(QLatin1Char('\n'));
        const int shown = refused > 6 ? 6 : refused;
        QVERIFY2(told1.size() == shown && (act == QLatin1String("choose") || shown == lines), qPrintable(told.first()));
        QVERIFY2(told1.first().startsWith(act == QLatin1String("swap") ? QStringLiteral("The eyes of act-0.bmp ") : QStringLiteral("act-0.bmp")), qPrintable(told.first()));
        if (refused > 6) {
            QVERIFY2(told1.last().startsWith(QString::number(refused - 5) + QStringLiteral(" more files were not changed either.")), qPrintable(told.first()));
        }
        // the files that were changed are shown again before the message, which may be a dialog that waits
        QCOMPARE(order, act == QLatin1String("choose") ? QStringList{QStringLiteral("failed")} : QStringList({QStringLiteral("changed"), QStringLiteral("failed")}));
        qputenv("XDG_STATE_HOME", state);
        for (const QString &path : std::as_const(paths)) {
            QVERIFY(Picture::setFileChoice(path, {}));
        }
    }

    // The reasons a person reads are the layer's translated sentences, also those of a picture that cannot be read
    void theReasonsAreTranslated()
    {
        struct Marked : QTranslator {
            QString translate(const char *context, const char *source, const char *, int) const override
            {
                return QByteArrayView(context).startsWith("Stereo::") ? QLatin1Char('[') + QString::fromUtf8(source) + QLatin1Char(']') : QString();
            }
            bool isEmpty() const override { return false; }
        } translator;
        const QString damaged = m_dir.filePath(QStringLiteral("translated.jpg"));
        QVERIFY(writePicture(damaged, barkPair(), 1));
        QVERIFY(QFile::resize(damaged, 300));
        Picture::Options swap;
        swap.swapEyes = true;
        QVERIFY(Picture::setFileChoice(damaged, swap));
        const QString saveText = FileChoice().saveText();
        FileChoiceMenu menu;
        QStringList told;
        connect(&menu, &FileChoiceMenu::failed, this, [&told](const QString &message) {
            told << message;
        });
        menu.setFiles({damaged});
        Q_EMIT menu.aboutToShow();
        QCoreApplication::installTranslator(&translator);
        const auto back = qScopeGuard([&translator] {
            QCoreApplication::removeTranslator(&translator);
        });
        entry(menu, saveText)->trigger();
        QVERIFY2(told.size() == 1 && told.first().startsWith(QStringLiteral("[translated.jpg was not changed")) && told.first().contains(QStringLiteral(": [The picture could not be read: "))
                && told.first().endsWith(QStringLiteral("]]")), qPrintable(told.join(QLatin1Char('\n'))));
        QString problem;
        Picture::load(damaged + QStringLiteral(".absent"), {}, OutputMode::Stereo, &problem);
        QVERIFY2(problem.startsWith(QStringLiteral("[The picture could not be opened: ")), qPrintable(problem));
        QVERIFY(Picture::setFileChoice(damaged, {}));
    }

    // The answer kept for the size of the views is one file's: another of the same size in bytes, or the same path with
    // other content of that size, is asked anew
    void anotherFileOfTheSameSize()
    {
        const QString full = m_dir.filePath(QStringLiteral("same-full.png")), half = m_dir.filePath(QStringLiteral("same-half.png"));
        QVERIFY(writePicture(full, barkPair().scaled(3840, 540), 1) && writePicture(half, barkPair().scaled(960, 540), 1));
        QByteArray a = bytesOf(full), b = bytesOf(half);
        const qsizetype size = qMax(a.size(), b.size());
        a.append(QByteArray(size - a.size(), '\0')); // bytes after IEND, which a decoder leaves alone
        b.append(QByteArray(size - b.size(), '\0'));
        const auto put = [](const QString &path, const QByteArray &bytes) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        };
        QVERIFY(put(full, a) && put(half, b));
        Picture::Options packing;
        packing.inputLayout = Picture::Layout::SideBySide;
        QVERIFY(Picture::setFileChoice(full, packing) && Picture::setFileChoice(half, packing));
        QCOMPARE(Picture::fileViewSize(full), Picture::ViewSize::Full);
        QCOMPARE(Picture::fileViewSize(half), Picture::ViewSize::Half);
        FileChoiceMenu menu;
        QAction *halfViews = entry(menu, FileChoice().halfViewsText());
        const auto shown = [&](const QString &path) {
            menu.setFiles({path});
            Q_EMIT menu.aboutToShow();
            const bool is = halfViews->isVisible() && halfViews->isChecked();
            Q_EMIT menu.aboutToHide();
            return is;
        };
        QVERIFY(!shown(full));
        QVERIFY(shown(half));
        QVERIFY(!shown(full));
        QVERIFY(put(full, b));
        QVERIFY(shown(full));
        QVERIFY(Picture::setFileChoice(full, {}) && Picture::setFileChoice(half, {}));
    }

    // Row 1316: opening the menu opens no file for a kept swap, "Not 3D" or one eye, one file or several, the first time or
    // later, also when the program gives the files again from its own aboutToShow() handler, which runs after the menu's
    // (Dolphin does); a kept packing, whose size of the views is asked of the file, has it read once for as long as the
    // file and its choice stay. Red on 1.26.3, whose save entry decoded each file, and twice at the first opening.
    void openingTheMenuOpensNoFile()
    {
        QTemporaryDir folder(QDir::currentPath() + QStringLiteral("/opens-XXXXXX"));
        const QStringList files{folder.filePath(QStringLiteral("a.bmp")), folder.filePath(QStringLiteral("b.jpg")), folder.filePath(QStringLiteral("c.png"))};
        for (const QString &path : files) {
            QVERIFY(writePicture(path, barkPair(), 1));
        }
        Opens opens(folder.path());
        QVERIFY(opens.m_ok);
        opens.take();
        QVERIFY(!bytesOf(files.first()).isEmpty());
        QCOMPARE(opens.take(), 1); // the count counts
        QList<Picture::Options> choices(3);
        choices[0].swapEyes = true;
        choices[1].view = Picture::View::Mono;
        choices[2].view = Picture::View::LeftOnly;
        for (const Picture::Options &choice : choices) {
            for (const QString &path : files) {
                QVERIFY(Picture::setFileChoice(path, choice));
            }
            opens.take();
            FileChoiceMenu menu;
            QAction *save = entry(menu, FileChoice().saveText());
            bool layerFirst = false;
            connect(&menu, &QMenu::aboutToShow, this, [&] {
                layerFirst = save->isEnabled(); // the menu's own handler has already answered
                menu.setFiles(files);
            });
            menu.setFiles(files);
            for (int time = 0; time < 3; ++time) {
                Q_EMIT menu.aboutToShow();
                QVERIFY(layerFirst && save->isEnabled());
                Q_EMIT menu.aboutToHide();
                QCOMPARE(opens.take(), 0);
            }
        }
        // a kept packing: asked once, by the menu's own handler at the first opening, not again when the program gives the
        // files, nor at the next openings, and again once the file changed. inotify folds equal events that follow each
        // other unread into one, so each step is counted by itself, never several steps by their sum.
        Picture::Options packing;
        packing.inputLayout = Picture::Layout::SideBySide;
        const QString path = files.first();
        QVERIFY(Picture::setFileChoice(path, packing));
        opens.take();
        QVERIFY(Picture::fileViewSize(path) != Picture::ViewSize::Unknown);
        QVERIFY(opens.take() > 0);
        FileChoiceMenu menu;
        QAction *full = entry(menu, FileChoice().fullViewsText());
        QAction *half = entry(menu, FileChoice().halfViewsText());
        int byTheMenu = 0;
        connect(&menu, &QMenu::aboutToShow, this, [&] {
            byTheMenu = opens.take();
            menu.setFiles({path});
        });
        menu.setFiles({path});
        QCOMPARE(opens.take(), 0);
        for (int time = 0; time < 3; ++time) {
            Q_EMIT menu.aboutToShow();
            QVERIFY(full->isVisible() && full->isChecked() != half->isChecked());
            QCOMPARE(byTheMenu > 0, time == 0);
            QCOMPARE(opens.take(), 0); // by the files given again
            Q_EMIT menu.aboutToHide();
            QCOMPARE(opens.take(), 0);
        }
        const bool wasFull = full->isChecked();
        QVERIFY(writePicture(path, barkPair().scaled(wasFull ? QSize(960, 540) : QSize(3840, 540)), 1));
        opens.take();
        Q_EMIT menu.aboutToShow();
        QVERIFY(byTheMenu + opens.take() > 0);
        QCOMPARE(full->isChecked(), !wasFull);
        // the person's word for the size is what the menu shows next
        (wasFull ? full : half)->trigger();
        QCOMPARE(full->isChecked(), wasFull);
        Q_EMIT menu.aboutToHide();
        // and a file whose choice went is asked nothing
        QVERIFY(Picture::setFileChoice(path, {}));
        menu.setFiles({path});
        opens.take();
        Q_EMIT menu.aboutToShow();
        QVERIFY(!full->isVisible() && !entry(menu, FileChoice().saveText())->isEnabled());
        QCOMPARE(opens.take(), 0);
        for (const QString &file : files) {
            QVERIFY(Picture::setFileChoice(file, {}));
        }
    }

    // API 1.26.3 begins
    // The files, their kind and the files shown as pairs given at once: the same state as the three setters give, one after
    // the other (row 1316: a file manager fills the menu for thousands of files, and each setter reads the store)
    void theFilesAtOnce()
    {
        const QString pair = m_dir.filePath(QStringLiteral("once-pair.png"));
        const QString drawing = m_dir.filePath(QStringLiteral("once-drawing.png"));
        QVERIFY(QImage(64, 24, QImage::Format_RGB32).save(pair) && QImage(64, 24, QImage::Format_RGB32).save(drawing));
        FileChoiceMenu menu;
        menu.setFiles({drawing, pair}, FileChoiceMenu::Content::Picture, {pair});
        QCOMPARE(menu.files(), QStringList({drawing, pair}));
        QCOMPARE(menu.content(), FileChoiceMenu::Content::Picture);
        QVERIFY(menu.swapEyesAction()->isEnabled());
        menu.swapEyesAction()->trigger();
        QVERIFY(Picture::fileChoice(pair).swapEyes && !Picture::hasFileChoice(drawing));
        QVERIFY(Picture::setFileChoice(pair, {}));
        menu.setFiles({drawing}, FileChoiceMenu::Content::Video, {});
        QCOMPARE(menu.content(), FileChoiceMenu::Content::Video);
        QVERIFY(!menu.swapEyesAction()->isEnabled());
    }
    // API 1.26.3 ends

    // The program's word per file (row 1316, Dolphin +stereo3d12): the files it shows as pairs. The swap is offered when
    // one of them is, or when a file keeps a swap to take back, and written only into those; the save is offered for a file
    // that keeps a choice.
    void aSwapOnlyForTheFilesShownAsPairs()
    {
        const QString pair = m_dir.filePath(QStringLiteral("named-pair.png"));
        const QString drawing = m_dir.filePath(QStringLiteral("named-drawing.png"));
        QVERIFY(QImage(QStringLiteral(TWOPICTURES_DIR "/samples/473y-21-bark-real-photograph-Robbie-Sproule-CC-BY-2.0-side-by-side-3840x1080.png"))
                    .scaled(1920, 540, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                    .save(pair));
        QVERIFY(QImage(QStringLiteral(TWOPICTURES_DIR "/samples/guide-drawing-01-workflow-six-steps-white.png")).save(drawing));
        QVERIFY(Picture::setFileChoice(pair, {}) && Picture::setFileChoice(drawing, {}));
        FileChoiceMenu menu;
        QAction *swap = nullptr;
        QAction *save = nullptr;
        const QList<QAction *> all = menu.findChildren<QAction *>();
        for (QAction *action : all) {
            if (action->text() == FileChoice().swapText()) {
                swap = action;
            } else if (action->text() == FileChoice().saveText()) {
                save = action;
            }
        }
        QVERIFY(swap && save);
        // only flat files: nothing to swap, nothing to save
        menu.setFiles({drawing});
        menu.setFilesShownAsPair({});
        Q_EMIT menu.aboutToShow();
        QVERIFY(!swap->isEnabled() && !save->isEnabled());
        Q_EMIT menu.aboutToHide();
        // the pair and the drawing, the pair named: the swap goes into the pair alone
        menu.setFiles({drawing, pair});
        menu.setFilesShownAsPair({pair});
        QVERIFY(swap->isEnabled() && !swap->isChecked());
        swap->trigger();
        QVERIFY(Picture::fileChoice(pair).swapEyes);
        QVERIFY(!Picture::hasFileChoice(drawing));
        // the drawing kept as Not 3D keeps a choice: the save is offered and answers when chosen
        Picture::Options flat;
        flat.view = Picture::View::Mono;
        QVERIFY(Picture::setFileChoice(drawing, flat));
        menu.setFiles({drawing});
        menu.setFilesShownAsPair({});
        Q_EMIT menu.aboutToShow();
        QVERIFY(save->isEnabled());
        Q_EMIT menu.aboutToHide();
        menu.setFiles({drawing, pair});
        menu.setFilesShownAsPair({pair});
        Q_EMIT menu.aboutToShow();
        QVERIFY(save->isEnabled());
        Q_EMIT menu.aboutToHide();
        // a kept swap is offered back where the file is shown flat (Not 3D aside): here the drawing given a swap by hand
        QVERIFY(Picture::setFileChoice(drawing, {}));
        Picture::Options swapped;
        swapped.swapEyes = true;
        QVERIFY(Picture::setFileChoice(drawing, swapped));
        menu.setFiles({drawing});
        menu.setFilesShownAsPair({});
        QVERIFY(swap->isEnabled() && swap->isChecked());
        swap->trigger();
        QVERIFY(!Picture::hasFileChoice(drawing));
        QVERIFY(Picture::setFileChoice(pair, {}));
    }

    // Row 1316: nothing that needs a file decoded is found when the files are set (a file manager sets them at every
    // change of the selection); the size of the views is found when the menu is about to be shown.
    void theMenuDecidesWhenShown()
    {
        Picture::Options given;
        given.inputLayout = Picture::Layout::SideBySide;
        QVERIFY(Picture::setFileChoice(m_picture, given));
        FileChoiceMenu menu;
        QAction *half = nullptr;
        const QList<QAction *> all = menu.findChildren<QAction *>();
        for (QAction *action : all) {
            if (action->text() == FileChoice().halfViewsText()) {
                half = action;
            }
        }
        QVERIFY(half);
        menu.setFiles({m_picture});
        QVERIFY2(!half->isVisible(), "the size of the views was found when the files were set");
        Q_EMIT menu.aboutToShow();
        QVERIFY(half->isVisible());
        Q_EMIT menu.aboutToHide();
        QVERIFY(Picture::setFileChoice(m_picture, {}));
    }

    void thePictureShowsTheChoice()
    {
        // StereoPicture decodes through the layer with the file's path, so the stored choice applies; refresh() is what
        // a program calls on changed().
        QImage pair(64, 16, QImage::Format_RGB32);
        pair.fill(Qt::red);
        const QString path = m_dir.filePath(QStringLiteral("wide.png"));
        QVERIFY(pair.save(path));
        QQmlEngine engine;
        const std::unique_ptr<QObject> item(
            create(engine, "import QtQuick\nimport org.sparky.stereo\nStereoPicture { width: 64; height: 16 }"));
        QVERIFY(item);
        item->setProperty("source", QUrl::fromLocalFile(path));
        // 4:1 is no pair by its shape
        QVERIFY(!item->property("stereo").toBool());
        FileChoice choice;
        choice.setSources({QUrl::fromLocalFile(path)});
        QVERIFY(choice.choose(QStringLiteral("sideBySideLeftFirst")));
        QVERIFY(!item->property("stereo").toBool());
        QVERIFY(QMetaObject::invokeMethod(item.get(), "refresh"));
        QVERIFY(item->property("stereo").toBool());
        QCOMPARE(item->property("pictureSize").toSize(), QSize(32, 16));
        QVERIFY(choice.choose(QStringLiteral("mono")));
        QVERIFY(QMetaObject::invokeMethod(item.get(), "refresh"));
        QVERIFY(!item->property("stereo").toBool());
    }
};
QTEST_MAIN(FileChoiceQmlTest)
#include "filechoiceqmltest.moc"
