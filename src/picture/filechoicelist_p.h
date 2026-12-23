// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
#pragma once
#include "picture.h"
#include <QList>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <functional>

namespace Stereo
{
// The one list behind the per-file choice menu, whatever toolkit shows it: the entries with their words, what each
// chooses, which of them is the file's choice now, and the writes to the shared store. The widgets' FileChoiceMenu and
// the QML FileChoice are two faces of this list and hold none of their own, so a QWidget program and a QML program
// offer the same packings in the same words (filechoicemenu.h ties each to its clause).
class FileChoiceList : public QObject
{
    Q_OBJECT
public:
    // Where an entry is shown: at the top (Automatic, Not 3D), with the packings one picture holds whole, or in one of
    // the four sub-menus.
    enum class Group { Top, Whole, Interleaved, Sequence, Anaglyph, Depth };
    struct Entry {
        // a name that does not change with the language, for a program's shortcut: the entry's Stereo3DLayout word, the
        // one a file's mark uses for the same thing (stereo_policy_read_mark(): "sideBySideRightFirst", "topBottomLeftFirst",
        // "rowInterleavedLeftFirst", "depthSideBySidePictureFirst", "anaglyphCyanRed", "mono" for Not 3D); "automatic" for
        // no choice, and "anaglyphAmberBlue" for the pair no mark names yet
        QString id;
        QString text;
        Group group = Group::Top;
        Picture::Layout layout = Picture::Layout::None;
        Picture::EyeOrder order = Picture::EyeOrder::LeftFirst;
        Picture::AnaglyphColorPair anaglyph = Picture::AnaglyphColorPair::None;
        Picture::View view = Picture::View::Stereo;
        bool videoOnly = false;
    };

    explicit FileChoiceList(QObject *parent = nullptr);

    const QList<Entry> &entries() const;
    int indexOf(const QString &id) const;

    static QString title();
    static QString groupTitle(Group group);
    static QString swapText();
    static QString swapToolTip();
    static QString swapWhatsThis();
    static QString saveText();
    static QString saveToolTip();
    // The two sizes of the views of a picture without a mark given side by side or top and bottom (row 747): the words
    // of the players' input list for the same idea ("Side by Side, Half Size Views", Dragon and Plank Player)
    static QString halfViewsText();
    static QString fullViewsText();
    static QString viewSizeToolTip();
    // The words of the program's own "Enable 3D" (filechoicemenu.h, Enable3DAction), which is not an entry of this list:
    // they live here so that the widgets' and the QML face, and the catalogues, hold them once.
    static QString enable3DText();
    static QString enable3DToolTip();

    void setFiles(const QStringList &paths);
    QStringList files() const;
    void setVideo(bool video);
    bool video() const;
    // One word for the list: the program shows its files as pairs (true, the default) or flat. For one file it is that
    // file's; for several, a swap is written only into the files the layer itself shows as pairs (row 1316). Forgets the
    // per-file word of setPairFiles().
    void setShownAsPair(bool pair);
    bool shownAsPair() const;
    // The program's word per file (row 1316): which of the files it shows as pairs now; a file not named is shown flat.
    // The swap is offered when one of them is (or a file keeps a swap to take back) and written only into those.
    void setPairFiles(const QStringList &paths);
    // The files, their kind and the program's word per file at once: the store is read once for the three
    void setFiles(const QStringList &paths, bool video, const QStringList &pairs);
    // The same for a selection of pictures and videos together: video is the kind of the first file, which decides the list
    // shown, others are the files of the other kind among paths, and leftOut are further files of the selection the program
    // shows flat and offers no list for: no act changes them, and each act names them with that reason
    void setFiles(const QStringList &paths, bool video, const QStringList &pairs, const QStringList &others, const QStringList &leftOut);
    void setShownAsOneView(const QList<Picture::Layout> &layouts);
    QList<Picture::Layout> shownAsOneView() const;

    // The state of entry index for the first file: its words (with the note for a packing shown as one view here),
    // whether it is that file's choice, whether it is offered for this kind of file, whether it can be chosen.
    QString text(int index) const;
    bool isChosen(int index) const;
    bool isOffered(int index) const;
    bool isEnabled() const;
    // The entry that is the first file's choice, -1 without a file
    int chosen() const;
    // The sub-menu of a video's packings is offered for a video, and for any file whose choice is one of them
    bool isGroupOffered(Group group) const;
    bool swapEyes() const;
    bool isSwapEnabled() const;
    // Whether a file of the list keeps a choice, by the store alone: no file is opened to say it, so opening a menu costs
    // nothing for it. What can go into which file is answered by save(), file by file (row 1316).
    bool isSaveEnabled() const;
    // Whether the first file's views have a size to choose (Picture::fileViewSize() is Half or Full), and which; asked
    // when it is read (the file may be decoded), not at refresh() (row 1316: a file manager refreshes the list at every
    // change of the selection), and once for a file that stays as it is with the same choice
    bool isViewSizeOffered() const;
    bool halfViews() const;

    // The person's acts; each keeps the choice of every file, says changed() for those that were kept and then failed(),
    // once for the act, for those that were not: one message with a line for each file (tell()). With several files selected
    // each one gets the act or is named with its reason, whatever the act (answers()); one that is as the person asked for it
    // already (a swap in the wished state) needs no word. A file that is not there any more is named by every act.
    void choose(int index);
    void setSwapEyes(bool swap);
    // Keeps half (true) or full size views for every file whose views have a size to choose; one that has none (any more) is
    // named in failed() with the reason
    void setHalfViews(bool half);
    // Writes each file's correction into the file; a file that keeps a choice and was not written is named in failed()
    // with the reason, one file as several, and keeps its choice; one whose choice another program took away since the
    // save was offered is named too, and so is one that was written but whose kept choice could not be removed.
    // In every act a file selected by two names (a picture and a link to it) is one file: acted on and told of once.
    void save();
    // Reads the store again (another program may have changed it)
    void refresh();

Q_SIGNALS:
    void stateChanged();
    void changed(const QStringList &paths);
    void failed(const QString &message);

private:
    // What a person is told of a file, and the file itself for the log
    struct Reason {
        QString file;
        QString said;
    };
    // A file of an act, with every name the person selected for it
    struct ActFile {
        QString path;
        QStringList names;
    };
    // An act on the files of the list (listed), looked at when it starts: those that are there (files) and those that are not
    // any more (gone); the names of those it changed, the reasons it gave in the order of the files, and the files that are
    // as the person asked for them already
    struct Act {
        QList<ActFile> listed, files;
        QSet<QString> gone;
        QStringList done;
        QList<Reason> reasons;
        QSet<QString> asAsked;
    };
    static QList<ActFile> actFiles(const QStringList &paths);
    Act startAct() const;
    // The act's reasons and those of the files it left as they were without one: the rule every act has (filechoicelist.cpp)
    QList<Reason> answers(const Act &act, const QString &gone, const std::function<QString(const ActFile &)> &unchanged,
        const std::function<bool(const Picture::Options &)> &keptAsAsked) const;
    void finish(const Act &act, const QString &gone, const std::function<QString(const ActFile &)> &unchanged, const std::function<bool(const Picture::Options &)> &keptAsAsked);
    // failed() for the whole act: the reasons, a line for each file, in one message
    void tell(const QList<Reason> &reasons);
    bool isVideo(const QString &file) const;
    QList<Entry> m_entries;
    QStringList m_files;
    QList<Picture::Layout> m_oneView;
    Picture::Options m_first;
    int m_chosen = -1;
    // the program's word for one file shown as a pair (a swap is written into it)
    bool pairWord(const QString &file) const;
    // Whether a swap is written into the file; problem gets the reason where the layer was asked and could not judge it
    bool shownAsPairForWriting(const QString &file, const Picture::Options &choice, QString *problem) const;
    // Whether what is kept for the file corrects a pair; problem as above
    bool corrects(const QString &file, QString *problem) const;
    void knowSave() const;
    void knowViewSize() const;

    bool m_video = false;
    bool m_pair = true;
    QSet<QString> m_pairFiles;
    bool m_pairFilesGiven = false;
    // the files of the other kind than m_video says, and those of the selection the program has no list for
    QSet<QString> m_others;
    QStringList m_leftOut;
    bool m_swapEnabled = false;
    bool m_swapChecked = false;
    mutable bool m_saveKnown = false;
    // the files that kept a choice when the save was offered (knowSave())
    mutable QSet<QString> m_keepers;
    // What the answer to the size of the views rests on: the first file as it stands on the disk, and what is kept for it
    struct ViewSizeQuestion {
        QString file;
        Picture::Layout layout = Picture::Layout::None;
        Picture::AnaglyphColorPair anaglyph = Picture::AnaglyphColorPair::None;
        Picture::View view = Picture::View::Stereo;
        int views = 0;
        QList<qint64> state;
        bool operator==(const ViewSizeQuestion &) const = default;
    };
    ViewSizeQuestion viewSizeQuestion() const;
    mutable ViewSizeQuestion m_viewSizeAsked;
    mutable bool m_viewSizeKnown = false;
    mutable Picture::ViewSize m_viewSize = Picture::ViewSize::Unknown;
};

// Whether the file is shown as a pair by its marks, the person's packing and swap, its shape and its halves, leaving the
// person's view of it aside (Not 3D, one eye): a sample decoded as for a thumbnail (picture.cpp)
// problem, when given, gets the reason where the file gives no picture to ask (Picture::loadPair())
bool pairLeavingViewAside(const QString &path, QString *problem = nullptr);
}
