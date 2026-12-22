// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
#include "filechoicelist_p.h"
#include "stereo-policy.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <sys/stat.h>

using namespace Stereo;

namespace
{
using Layout = Picture::Layout;
using Order = Picture::EyeOrder;
using Anaglyph = Picture::AnaglyphColorPair;
using View = Picture::View;
using Group = FileChoiceList::Group;
using Entry = FileChoiceList::Entry;

// The words are the menu's (the context Stereo::FileChoiceMenu): one context for the widgets' and the QML face, so the
// catalogues hold each sentence once.

// one flat picture whatever else is kept; a view of one eye is another program's choice and reads as a pair here
bool sameInput(const Entry &entry, const Picture::Options &options)
{
    if (options.view == View::Mono) {
        return entry.view == View::Mono;
    }
    return entry.view == View::Stereo && entry.layout == options.inputLayout && entry.anaglyph == options.anaglyph
        && (entry.layout == Layout::None || entry.order == options.inputOrder);
}
}

FileChoiceList::FileChoiceList(QObject *parent)
    : QObject(parent)
{
    // The packings of RFC 9559 StereoMode and H.264/H.265 Table D-8 (filechoicemenu.h has the list by clause), the
    // anaglyph colour pairs, and the picture-with-depth layouts of docs/depth-marks.md. Views that alternate in time or
    // in a stream's blocks are not in one picture, so those entries are a video's; MultiView and DepthSeparate need a
    // second image, layer or track in the file and are nothing to choose by hand.
    for (size_t index = 0; index < stereo_policy_input_format_count(); ++index) {
        const auto *entry = stereo_policy_input_format_at(index);
        m_entries.append({QString::fromLatin1(entry->id), QCoreApplication::translate("Stereo::FileChoiceMenu", entry->text),
                          Group(entry->group), Layout(entry->layout), Order(entry->order), Anaglyph(entry->anaglyph),
                          View(entry->view), bool(entry->video_only)});
    }
    refresh();
}

const QList<FileChoiceList::Entry> &FileChoiceList::entries() const { return m_entries; }

int FileChoiceList::indexOf(const QString &id) const
{
    for (int index = 0; index < m_entries.size(); ++index) {
        if (m_entries.at(index).id == id) {
            return index;
        }
    }
    return -1;
}

QString FileChoiceList::title() { return QCoreApplication::translate("Stereo::FileChoiceMenu", "3D Input Format"); }

QString FileChoiceList::groupTitle(Group group)
{
    switch (group) {
    case Group::Interleaved:
        return QCoreApplication::translate("Stereo::FileChoiceMenu", "Interleaved");
    case Group::Sequence:
        return QCoreApplication::translate("Stereo::FileChoiceMenu", "One view after the other");
    case Group::Anaglyph:
        return QCoreApplication::translate("Stereo::FileChoiceMenu", "Anaglyph");
    case Group::Depth:
        return QCoreApplication::translate("Stereo::FileChoiceMenu", "Picture and depth");
    default:
        return {};
    }
}

QString FileChoiceList::swapText() { return QCoreApplication::translate("Stereo::FileChoiceMenu", "Swap left and right eyes"); }

QString FileChoiceList::swapToolTip() { return QCoreApplication::translate("Stereo::FileChoiceMenu", "Show each eye the other view of this file"); }

QString FileChoiceList::swapWhatsThis()
{
    return QCoreApplication::translate("Stereo::FileChoiceMenu",
        "A stereo picture holds a view for each eye. When a file has them the wrong way round, this swaps them for this "
        "file. The choice is kept with the program's own state: the file is not changed.");
}

QString FileChoiceList::enable3DText() { return QCoreApplication::translate("Stereo::FileChoiceMenu", "Enable 3D"); }

QString FileChoiceList::enable3DToolTip()
{
    return QCoreApplication::translate("Stereo::FileChoiceMenu",
        "Show stereo pictures in 3D. When it is off, every picture is shown flat; to show one file flat, choose Not 3D for it "
        "in 3D Input Format.");
}

QString FileChoiceList::saveText() { return QCoreApplication::translate("Stereo::FileChoiceMenu", "Save the correction into the file"); }

QString FileChoiceList::saveToolTip()
{
    return QCoreApplication::translate("Stereo::FileChoiceMenu", "Write this correction into the file itself, so every program and device reads it");
}

QString FileChoiceList::halfViewsText() { return QCoreApplication::translate("Stereo::FileChoiceMenu", "Half size views"); }

QString FileChoiceList::fullViewsText() { return QCoreApplication::translate("Stereo::FileChoiceMenu", "Full size views"); }

QString FileChoiceList::viewSizeToolTip()
{
    return QCoreApplication::translate("Stereo::FileChoiceMenu",
        "Half size views were squeezed into one picture's frame, as a 3D television or a game saves them, and each is shown at "
        "the frame's shape; full size views are whole pictures, each shown at its own shape. The size is guessed from the "
        "picture's shape; the choice is kept with the program's own state: the file is not changed.");
}

QStringList FileChoiceList::files() const { return m_files; }

void FileChoiceList::setFiles(const QStringList &paths)
{
    m_files = paths;
    refresh();
}

bool FileChoiceList::video() const { return m_video; }

void FileChoiceList::setVideo(bool video)
{
    m_video = video;
    refresh();
}

bool FileChoiceList::shownAsPair() const { return m_pair; }

void FileChoiceList::setShownAsPair(bool pair)
{
    m_pair = pair;
    m_pairFilesGiven = false;
    m_pairFiles.clear();
    refresh();
}

void FileChoiceList::setPairFiles(const QStringList &paths)
{
    m_pairFiles = QSet<QString>(paths.cbegin(), paths.cend());
    m_pairFilesGiven = true;
    refresh();
}

void FileChoiceList::setFiles(const QStringList &paths, bool video, const QStringList &pairs)
{
    m_files = paths;
    m_video = video;
    m_pairFiles = QSet<QString>(pairs.cbegin(), pairs.cend());
    m_pairFilesGiven = true;
    refresh();
}

bool FileChoiceList::pairWord(const QString &file) const { return m_pairFilesGiven ? m_pairFiles.contains(file) : m_pair; }

bool FileChoiceList::shownAsPairForWriting(const QString &file, const Picture::Options &choice, QString *problem) const
{
    problem->clear();
    // one word for several files says that some are pairs, not which: the layer's own verdict of each (row 1316)
    if (m_pairFilesGiven || !m_pair || m_files.size() == 1) {
        return pairWord(file);
    }
    // the packing the person gave the file says it (a video's too, which the layer cannot open)
    return choice.inputLayout != Layout::None || choice.anaglyph != Anaglyph::None || pairLeavingViewAside(file, problem);
}

namespace
{
// A file the save can write a mark into, by its first bytes: a JPEG (JPS and MPO are) or a PNG
bool carriesMark(const QString &path)
{
    QFile file(path);
    const QByteArray start = file.open(QIODevice::ReadOnly) ? file.read(8) : QByteArray();
    return start.startsWith("\xff\xd8") || start == QByteArray("\x89PNG\r\n\x1a\n", 8);
}
}

bool FileChoiceList::corrects(const QString &file, QString *problem) const
{
    problem->clear();
    const Picture::Options choice = Picture::fileChoice(file);
    if (choice.view == View::Stereo && (choice.inputLayout != Layout::None || choice.anaglyph != Anaglyph::None)) {
        // the packing the person gave the file: it is shown as a pair by it
        return true;
    }
    if (m_video) {
        return choice.swapEyes;
    }
    // Not 3D, one eye or a swap alone: a correction of 3D content only where the file is a pair leaving the view aside (a
    // swap kept for a picture says nothing of what it is, row 1316)
    return (choice.view != View::Stereo || choice.swapEyes) && pairLeavingViewAside(file, problem);
}

void FileChoiceList::knowSave() const
{
    if (!m_saveKnown) {
        // the store's word alone: no file is opened for the menu, and save() answers for each file when the person asks.
        // Which files kept a choice stays known, so that one cleared by another program before the save is told of.
        m_keepers.clear();
        for (const QString &file : m_files) {
            if (Picture::hasFileChoice(file)) {
                m_keepers.insert(file);
            }
        }
        m_saveKnown = true;
    }
}

void FileChoiceList::tell(const QStringList &reasons)
{
    if (reasons.isEmpty()) {
        return;
    }
    // One act, one message, a line for each file: a program shows one message at a time (a message bar replaces its text),
    // so a message per file would leave the last one alone to be read (row 1316). A list longer than a window has room for
    // is shortened, and says how many it leaves out; one line is never left out for the line that would say so.
    constexpr qsizetype shown = 5;
    QStringList lines = reasons;
    if (lines.size() > shown + 1) {
        lines = reasons.first(shown);
        lines.append(QCoreApplication::translate("Stereo::FileChoiceMenu",
            "%n more files were not changed either. Select fewer files to read the reason for each.", nullptr, int(reasons.size() - shown)));
    }
    Q_EMIT failed(lines.join(QLatin1Char('\n')));
}

FileChoiceList::ViewSizeQuestion FileChoiceList::viewSizeQuestion() const
{
    ViewSizeQuestion question;
    // the size of the views is a picture's question: a video's views are sized by its stream (row 747 changes no video)
    if (m_files.isEmpty() || m_video) {
        return question;
    }
    question.file = m_files.first();
    question.layout = m_first.inputLayout;
    question.anaglyph = m_first.anaglyph;
    question.view = m_first.view;
    const QByteArray name = QFile::encodeName(question.file);
    stereo_policy_file_views(name.constData(), &question.views);
    struct stat state {};
    if (stat(name.constData(), &state) == 0) {
        question.state = {qint64(state.st_dev), qint64(state.st_ino), qint64(state.st_size), qint64(state.st_mtim.tv_sec), qint64(state.st_mtim.tv_nsec),
            qint64(state.st_ctim.tv_sec), qint64(state.st_ctim.tv_nsec)};
    }
    return question;
}

void FileChoiceList::knowViewSize() const
{
    if (m_viewSizeKnown) {
        return;
    }
    // The answer may need the file decoded (seconds for a large HEIF), so it stays for as long as the file and what is kept
    // for it are the same: a program that gives the menu its files again while it opens (Dolphin's own aboutToShow()
    // handler runs after the menu's) does not have them decoded again (row 1316).
    const ViewSizeQuestion question = viewSizeQuestion();
    if (question != m_viewSizeAsked) {
        m_viewSize = question.file.isEmpty() ? Picture::ViewSize::Unknown : Picture::fileViewSize(question.file);
        m_viewSizeAsked = question;
    }
    m_viewSizeKnown = true;
}

QList<Picture::Layout> FileChoiceList::shownAsOneView() const { return m_oneView; }

void FileChoiceList::setShownAsOneView(const QList<Picture::Layout> &layouts)
{
    m_oneView = layouts;
    refresh();
}

void FileChoiceList::refresh()
{
    const bool any = !m_files.isEmpty();
    m_first = any ? Picture::fileChoice(m_files.first()) : Picture::Options();
    m_chosen = -1;
    for (int index = 0; any && index < m_entries.size(); ++index) {
        if (sameInput(m_entries.at(index), m_first)) {
            m_chosen = index;
            break;
        }
    }
    // The swap corrects a pair, per file (row 1316): offered when a file of the list is shown as a pair (the program's
    // word for it) or keeps a swap to take back, never for one flat picture; its mark is the first such file's.
    m_swapEnabled = false;
    m_swapChecked = false;
    for (int index = 0; index < m_files.size(); ++index) {
        const Picture::Options choice = index == 0 ? m_first : Picture::fileChoice(m_files.at(index));
        if (choice.view != View::Mono && (choice.swapEyes || pairWord(m_files.at(index)))) {
            m_swapEnabled = true;
            m_swapChecked = choice.swapEyes;
            break;
        }
    }
    // the save and the size of the views are found when asked (knowSave(), knowViewSize())
    m_saveKnown = false;
    m_viewSizeKnown = false;
    Q_EMIT stateChanged();
}

QString FileChoiceList::text(int index) const
{
    const Entry &entry = m_entries.at(index);
    return entry.layout != Layout::None && m_oneView.contains(entry.layout)
        ? QCoreApplication::translate("Stereo::FileChoiceMenu", "%1 (one view shown here)").arg(entry.text)
        : entry.text;
}

int FileChoiceList::chosen() const { return m_chosen; }

bool FileChoiceList::isChosen(int index) const { return index == m_chosen; }

bool FileChoiceList::isOffered(int index) const
{
    // an entry of the other kind of file is not offered; one that is this file's choice is always shown, so the list
    // never hides what is kept
    return m_video || !m_entries.at(index).videoOnly || index == m_chosen;
}

bool FileChoiceList::isEnabled() const { return !m_files.isEmpty(); }

bool FileChoiceList::isGroupOffered(Group group) const
{
    return group != Group::Sequence || m_video || (m_chosen >= 0 && m_entries.at(m_chosen).group == Group::Sequence);
}

bool FileChoiceList::swapEyes() const { return !m_files.isEmpty() && (m_swapEnabled ? m_swapChecked : m_first.swapEyes); }

bool FileChoiceList::isSwapEnabled() const { return m_swapEnabled; }

bool FileChoiceList::isSaveEnabled() const
{
    knowSave();
    return !m_keepers.isEmpty();
}

bool FileChoiceList::isViewSizeOffered() const
{
    knowViewSize();
    return m_viewSize != Picture::ViewSize::Unknown;
}

bool FileChoiceList::halfViews() const
{
    knowViewSize();
    return m_viewSize == Picture::ViewSize::Half;
}

void FileChoiceList::choose(int index)
{
    if (index < 0 || index >= m_entries.size()) {
        return;
    }
    const Entry entry = m_entries.at(index);
    QStringList done, reasons;
    for (const QString &file : std::as_const(m_files)) {
        Picture::Options choice = Picture::fileChoice(file);
        choice.inputLayout = entry.layout;
        choice.inputOrder = entry.order;
        choice.anaglyph = entry.anaglyph;
        choice.view = entry.view;
        QString error;
        if (Picture::setFileChoice(file, choice, &error)) {
            done.append(file);
        } else {
            reasons.append(QFileInfo(file).fileName() + QLatin1String(": ") + error);
        }
    }
    refresh();
    if (!done.isEmpty()) {
        Q_EMIT changed(done);
    }
    tell(reasons);
}

void FileChoiceList::setSwapEyes(bool swap)
{
    QStringList done, reasons;
    for (const QString &file : std::as_const(m_files)) {
        Picture::Options choice = Picture::fileChoice(file);
        if (choice.swapEyes == swap) {
            continue;
        }
        // a swap is written only into a file shown as a pair (row 1316: one in a list of several is no word for a flat
        // picture beside it); a kept swap can always be taken back
        QString problem;
        if (swap && (choice.view == View::Mono || !shownAsPairForWriting(file, choice, &problem))) {
            // never dropped without a word: a file the layer cannot judge (a video, a damaged picture) says so
            if (!problem.isEmpty()) {
                reasons.append(QCoreApplication::translate("Stereo::FileChoiceMenu",
                    "The eyes of %1 were not swapped: among several files, this program cannot tell whether it is shown in 3D. Swap them with only this file selected. (%2)")
                        .arg(QFileInfo(file).fileName(), problem));
            }
            continue;
        }
        choice.swapEyes = swap;
        QString error;
        if (Picture::setFileChoice(file, choice, &error)) {
            done.append(file);
        } else {
            reasons.append(QFileInfo(file).fileName() + QLatin1String(": ") + error);
        }
    }
    refresh();
    if (!done.isEmpty()) {
        Q_EMIT changed(done);
    }
    tell(reasons);
}

void FileChoiceList::setHalfViews(bool half)
{
    const Picture::ViewSize size = half ? Picture::ViewSize::Half : Picture::ViewSize::Full;
    QStringList done, reasons;
    for (const QString &file : std::as_const(m_files)) {
        const Picture::ViewSize now = m_video ? Picture::ViewSize::Unknown : Picture::fileViewSize(file);
        // a file whose views have no size to choose keeps nothing; the size it already shows is kept as the person's word
        if (now == Picture::ViewSize::Unknown) {
            continue;
        }
        QString error;
        if (Picture::setFileViewSize(file, size, &error)) {
            if (now != size) {
                done.append(file);
            }
        } else {
            reasons.append(QFileInfo(file).fileName() + QLatin1String(": ") + error);
        }
    }
    refresh();
    if (!done.isEmpty()) {
        Q_EMIT changed(done);
    }
    tell(reasons);
}

void FileChoiceList::save()
{
    QStringList done, reasons;
    knowSave();
    const QSet<QString> keepers = m_keepers; // as the menu showed them
    for (const QString &file : std::as_const(m_files)) {
        // every file that keeps a choice gets its answer, one file as several: written, or the reason it was not (row 1316)
        if (!Picture::hasFileChoice(file)) {
            // one that kept a choice when the save was offered is told of too: no click without an answer
            if (keepers.contains(file)) {
                reasons.append(QCoreApplication::translate("Stereo::FileChoiceMenu",
                    "%1 was not changed: it has no 3D correction to save any more. Another program removed or saved it.").arg(QFileInfo(file).fileName()));
            }
            continue;
        }
        // the save itself says at once that a file of another format carries no mark; only a file that could carry one is
        // decoded to know whether its correction is for a pair
        QString problem;
        Picture::SaveResult result;
        if (m_video && !carriesMark(file)) {
            result = {false,
                QCoreApplication::translate("Stereo::FileChoiceMenu",
                    "A correction can be saved into pictures only, and this is a video. The correction kept for it still applies.")};
        } else if (!carriesMark(file) || corrects(file, &problem)) {
            result = Picture::saveFileChoice(file);
        } else {
            result = {false,
                !problem.isEmpty() ? problem
                                   : QCoreApplication::translate("Stereo::FileChoiceMenu",
                                         "The picture is not shown in 3D, so there is no 3D correction to write into it. If it holds two views, choose in \"3D Input Format\" how they are arranged, then save again.")};
        }
        if (result.success) {
            done.append(file);
        } else {
            reasons.append(
                QCoreApplication::translate("Stereo::FileChoiceMenu", "%1 was not changed and its correction is kept: %2").arg(QFileInfo(file).fileName(), result.error));
        }
    }
    refresh();
    if (!done.isEmpty()) {
        Q_EMIT changed(done);
    }
    tell(reasons);
}
