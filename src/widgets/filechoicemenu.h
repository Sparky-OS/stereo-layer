// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
#pragma once
#include "picture.h"
#include <QList>
#include <QMenu>
#include <QStringList>
#include <stereo_layer_export.h>

namespace Stereo
{
// The person's corrections of the input of one media file, as a menu any program shows for a file it shows in 3D,
// declared or not (a declaration can be wrong): the input packing chosen by hand, every packing a still can hold in
// either order, "Not 3D", "Half size views" and "Full size views" for a picture without a mark given side by side or top
// and bottom (Picture::fileViewSize(), row 747), and "Swap left and right eyes". The choice is kept per file in the shared store
// (Picture::setFileChoice()), never in the file, and applies at once to every program built on the layer. "Save the
// correction into the file" writes the file only because the person chose it, through the shared save
// (Picture::saveFileChoice()); the per-file choice is then unmarked again. It holds no output format: the screen's
// format is the compositor's. The program gives the files (setFiles()) and shows the menu only for files it shows
// as pairs or that have a choice (Picture::hasFileChoice()); it shows them again on changed(), and says failed().
//
// The list follows what the files are (setContent()). For pictures: every packing one picture can hold. For videos:
// every packing the layer's video reader knows, each with both orders, which is every value a stream or a container
// can declare:
//   side by side                 H.264 D.2.26 and H.265 D.3.16 frame_packing_arrangement_type 3; RFC 9559 5.1.4.1.28.3
//                                StereoMode 1 and 11; st3d stereo_mode 2
//   top and bottom               type 4; StereoMode 3 and 2; st3d stereo_mode 1
//   rows, columns, checkerboard  types 2, 1 and 0 (H.264); StereoMode 7 and 6, 9 and 8, 5 and 4
//   side by side quincunx        type 3 with quincunx_sampling_flag
//   frames in turn               type 5, temporal interleaving
//   both views in one block      StereoMode 13 and 14
//   anaglyph                     StereoMode 10 (cyan and red) and 12 (green and magenta), and amber and blue
//   picture and depth            HDMI 1.4a 3D_Structure 0100 and 0101 and the layouts of docs/depth-marks.md
// A stream that carries its second view or its depth as a layer or a track of its own (MVC, MV-HEVC, an auxiliary
// depth stream) has nothing to choose by hand: the views are there or they are not. A packing the program cannot show
// in 3D where the menu is (a file manager's thumbnail is one frame, and one frame of a frame sequence is one view) is
// still listed, and the entry says so (setShownAsOneView()): the choice is kept for the programs that can.
class STEREO_LAYER_EXPORT FileChoiceMenu : public QMenu
{
    Q_OBJECT
public:
    explicit FileChoiceMenu(QWidget *parent = nullptr);
    ~FileChoiceMenu() override;

    // The local files the menu acts on; the marks show the choice of the first. Nothing is decoded here: what needs a
    // file decoded (the size of the views of a kept packing) is found when the menu is about to be shown, once for a file
    // that stays as it is, also when the files are given again by a program's own aboutToShow() handler.
    void setFiles(const QStringList &paths);
    QStringList files() const;

    // What the files are: it decides the list. Pictures by default.
    enum class Content { Picture, Video };
    void setContent(Content content);
    Content content() const;

    // Whether the program shows the files as pairs now. A viewer that offers the list for any picture it shows (an
    // unmarked picture gets its packing by hand there) says false for one it shows flat: the swap is a correction of a
    // pair and is then not offered, unless the file already has one to take back. True by default. The save is offered for
    // every file that keeps a choice, and answers when it is chosen: written, or failed() with the reason (row 1316).
    void setShownAsPair(bool pair);
    // The program's word per file (row 1316), for a menu that acts on several files: which of them it shows as pairs now
    // (each a path of setFiles()); a file not named is shown flat. The swap is offered when one of them is shown
    // as a pair or keeps a swap to take back, and goes only into those: a flat picture selected beside a pair is never
    // given a swap. setShownAsPair() returns to one word for the list.
    void setFilesShownAsPair(const QStringList &paths);

    // setContent(), setFiles() and setFilesShownAsPair() in one: the per-file store is read once, not three times. For a
    // program that fills the menu for many files, best when the menu is about to be shown.
    void setFiles(const QStringList &paths, Content content, const QStringList &shownAsPair);
    // The same for pictures and videos selected together (row 1316). content is the kind of the first file and decides the
    // list; otherKind names the files among paths that are of the other kind, so that each act treats a file as what it is: a
    // packing only a video has is not given to a picture, a correction is not saved into a video, and failed() names that file
    // with the reason. leftOut are the further pictures and videos of the selection the program shows flat and offers no
    // menu for: a packing chosen for the others is not given to them, and failed() says so.
    void setFiles(const QStringList &paths, Content content, const QStringList &shownAsPair, const QStringList &otherKind, const QStringList &leftOut);

    // The packings the program cannot show in 3D where this menu is: their entries stay and say that one view is
    // shown here. None by default.
    void setShownAsOneView(const QList<Picture::Layout> &layouts);

    // The swap as an action of its own, for a program's shortcut or toolbar: the same words, state and effect.
    QAction *swapEyesAction() const;

Q_SIGNALS:
    // The choice of these files changed (or was saved into them): show them again.
    void changed(const QStringList &paths);
    // Choices could not be kept, or saves were refused: once for each act of the person, after changed(). message says which
    // file, why and what was kept, a line ('\n') for each file, so a program shows it in a place that keeps line breaks and
    // that one message fills at a time. More than six files are shortened to five and the number of the rest (row 1316). A file
    // is named so that any label shows it: a long name shortened in the middle, no line break in it, and nothing a label takes
    // for a tag; the log category org.sparky.stereo.picture has each file's path and reason whole.
    void failed(const QString &message);

private:
    struct Private;
    Private *d;
};

// The program's own "Enable 3D", the first of a program's 3D options: checked, the program shows the pairs it shows in
// 3D (declared to the compositor); unchecked, it shows every picture flat and declares nothing. It is the program's
// switch for everything it shows, kept for as long as the program keeps it (the session, or its settings), and it
// corrects no file: "Not 3D" in FileChoiceMenu is the other thing, the input correction of one file, kept in the shared
// store for every program. One wording in every program on the layer; the QML face is Enable3DAction (org.sparky.stereo).
// Checkable and checked when made; its objectName is "stereo_enable_3d". The program connects toggled() to what it shows
// and sets the state it kept with setChecked(); a shortcut is the program's.
class STEREO_LAYER_EXPORT Enable3DAction : public QAction
{
    Q_OBJECT
public:
    explicit Enable3DAction(QObject *parent = nullptr);
    ~Enable3DAction() override;
};
}
