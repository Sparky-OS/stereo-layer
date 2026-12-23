#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
"""Mutations of the picture rules, each of which the test suite must fail (rows 1311, 1316 and 1318).

A test that passes whatever the code does proves nothing. Each mutation below changes one rule of src/picture in a copy of
the tree; the suite run on that copy must fail. A mutation the suite survives is a rule no test holds.

  mutants.py list                    the mutations, with the tests that hold each rule
  mutants.py run NAME SOURCE BUILD   copies SOURCE (without .git) to BUILD/src, applies NAME, builds it in BUILD/b with
                                     CMake and Ninja and runs ctest on NAME's tests; prints "NAME killed" (exit 0) or
                                     "NAME SURVIVED" (exit 1); exit 2 when the mutation's text is not found exactly as
                                     often as the table says (the code moved: the table needs its new form)

Run it where the layer's build dependencies are (debian/control's Build-Depends), with QT_QPA_PLATFORM=offscreen.
"""
import os
import shutil
import subprocess
import sys

PICTURE = 'src/picture/picture.cpp'
TESTS = 'unmarkedchoicetest|picturesavetest|twopicturestest|unmarkedwidetest|filechoiceqmltest|heifsizetest'

# name: (file, text, replacement, times the text is there, the rule it breaks)
MUTATIONS = {
    'swapkept': (PICTURE, 'facts->kept = stored.view == ', 'facts->kept = stored.swapEyes || stored.view == ', 1,
                 'a swap kept alone does not say what a file is: its halves and its colours are asked as without it'),
    'swapkept-attribute': (PICTURE, 'facts->kept = stored.view == ', 'facts->kept = swapKept || stored.view == ', 1,
                           'the same for a swap kept in the older attribute'),
    'righteye': (PICTURE, ' || stored.view == Picture::View::RightOnly;', ';', 1,
                 'a kept right-eye view stops the halves\' question'),
    'notasked': (PICTURE, '        logNotAsked(own, decision.panorama, shape, decision.anaglyph, why);', '        (void)why;', 1,
                 'the log says when the halves are not asked'),
    'fast': ('src/picture/twopictures.cpp', 'Qt::IgnoreAspectRatio, Qt::SmoothTransformation);',
             'Qt::IgnoreAspectRatio, Qt::FastTransformation);', 1, 'the halves\' sample is Qt\'s smooth reduction'),
    'shape-mark': (PICTURE, '    const Decision decision = decide(metadata, format, header, hasSecondImage(plain.imageCount(), format, metadata), {});\n    return decision.unmarked',
                   '    const Decision decision = decide(QString(), format, header, hasSecondImage(plain.imageCount(), format, metadata), {});\n    return decision.unmarked', 1,
                   'unmarkedInPairShape(): a file the reader gives a mark (Stereo3DLayout) is not offered a packing by its shape'),
    'ster-crc': (PICTURE, '            return crc == qFromBigEndian<quint32>(header.constData() + at + 9);', '            return true;', 1,
                 'the layer\'s own sTER walk takes a chunk as Qt\'s reader does: a wrong CRC is no mark'),
    # Not here: dropping unmarkedInPairShape()'s own sTER walk. With the edition's Qt, whose PNG reader gives a valid sTER
    # as the mark text on every route (the layer Depends on it), that walk decides nothing and the suite cannot fail it.
    'shape-panorama': (PICTURE, 'return decision.unmarked && decision.pixels && !decision.panorama;',
                       'return decision.unmarked && decision.pixels;', 1,
                       'unmarkedInPairShape(): a Photo Sphere is not offered a packing by its shape'),
    'shape-pixels': (PICTURE, 'return decision.unmarked && decision.pixels && !decision.panorama;',
                     'return decision.unmarked && !decision.panorama;', 1,
                     'unmarkedInPairShape(): a drawing (SVG) is not offered a packing by its shape'),
    'shown-shape': (PICTURE, 'QImage turnedAsShown(const QImage &stored, QImageIOHandler::Transformations turn)\n{\n',
                    'QImage turnedAsShown(const QImage &stored, QImageIOHandler::Transformations turn)\n{\n    return stored;\n', 1,
                    'an unmarked picture is judged and handed over as it is shown, after its own orientation'),
    'heif-turn': ('src/picture/heifsize.cpp', 'return turned ? size.transposed() : size;', 'return size;', 1,
                  'a HEIF turned a quarter by its own box is as large as it is shown'),
    'heif-alone': ('src/picture/heifsize.cpp', 'return box.type == "grpl";', 'return false;', 1,
                   'a HEIF with an entity group (a stereo pair is one) is not called unmarked from its boxes'),
    'save-asked-at-opening': ('src/picture/filechoicelist.cpp', '            if (Picture::hasFileChoice(file)) {\n                m_keepers', '            QString problem;\n            if (Picture::hasFileChoice(file) && corrects(file, &problem)) {\n                m_keepers', 1,
                              'whether the save is offered is the store\'s answer: no file is opened for it when the menu opens'),
    'view-size-once': ('src/picture/filechoicelist.cpp', '    if (question != m_viewSizeAsked) {', '    if (true) {', 1,
                       'the size of the views is asked of a file once for as long as it and its choice stay'),
    'refusals-one-by-one': ('src/picture/filechoicelist.cpp', "    Q_EMIT failed(lines.join(QLatin1Char('\\n')));", '    for (const QString &line : std::as_const(lines)) {\n        Q_EMIT failed(line);\n    }', 1,
                            'one act gives one message: a message bar shows one at a time'),
    'save-read-only': ('src/picture/picturesave.cpp', '    if (faccessat(', '    if (false && faccessat(', 1,
                       'a file the person made read-only is not replaced by the save'),
    'save-unreadable': (PICTURE, '    if (file.isOpen() && !head', '    if (!head', 1,
                        'a file that cannot be read is told that, not that it has another format'),
    'per-file-swap': ('src/picture/filechoicelist.cpp', '        if (!pair) {', '        if (false) {', 1,
                      'the swap goes only into the files shown as pairs'),
    'save-silent-flat': ('src/picture/filechoicelist.cpp', '            result = {false,\n                !problem', '            if (problem.isEmpty()) { continue; }\n            result = {false,\n                !problem', 1,
                         'a file whose correction corrects nothing is told so when the save is chosen'),
    'save-silent-alone': ('src/picture/filechoicelist.cpp', '            act.reasons.append({file.path,\n                QCoreApplication::translate("Stereo::FileChoiceMenu", "%1 was not changed and its', '            if (m_files.size() > 1) act.reasons.append({file.path,\n                QCoreApplication::translate("Stereo::FileChoiceMenu", "%1 was not changed and its', 1,
                          'one file selected alone gets the reason as one of several does'),
    'save-cleared-silent': ('src/picture/filechoicelist.cpp', 'return keepers.contains(name); })) {', 'return keepers.contains(name) && false; })) {', 1,
                            'a file whose choice was cleared since the save was offered is told of'),
    'save-format-first': ('src/picture/filechoicelist.cpp', '!carriesMark(file.path) || corrects(file.path, &problem)', 'corrects(file.path, &problem)', 1,
                          'a file of a format no mark goes into is told that, before anything is decoded'),
    'keepers-asked-again': ('src/picture/filechoicelist.cpp', '= m_keepers; // as the menu showed them', '= [this] { QSet<QString> now; for (const QString &f : m_files) { if (Picture::hasFileChoice(f)) now.insert(f); } return now; }();', 1,
                            'the files that kept a choice are those the menu showed, not those that keep one at the save'),
    'keepers-first-only': ('src/picture/filechoicelist.cpp', '                m_keepers.insert(file);\n', '                m_keepers.insert(file);\n                break;\n', 1,
                           'every file that kept a choice when the save was offered is remembered, not the first alone'),
    'refusals-one-dropped': ('src/picture/filechoicelist.cpp', '    for (const Reason &reason : reasons) {', '    for (const Reason &reason : reasons.size() > 1 ? reasons.mid(1) : reasons) {', 1,
                             'every refusal of one act is in the act\'s message'),
    'refusals-rest-unsaid': ('src/picture/filechoicelist.cpp', '        lines = lines.first(shown);\n        lines.append(', '        lines = lines.first(shown);\n        (void)(', 1,
                             'a shortened message says how many files it leaves out'),
    'refusals-shortened-at-six': ('src/picture/filechoicelist.cpp', 'if (lines.size() > shown + 1) {', 'if (lines.size() > shown) {', 1,
                                  'six reasons are all shown: "1 more file" would take the line of the reason it leaves out'),
    'refusals-shortened-above-eight': ('src/picture/filechoicelist.cpp', 'if (lines.size() > shown + 1) {', 'if (lines.size() > shown + 3) {', 1,
                                       'more than six reasons are shortened'),
    'refusals-count': ('src/picture/filechoicelist.cpp', 'int(reasons.size() - shown)', 'int(reasons.size() - shown + 1)', 1,
                       'the number of files a shortened message leaves out is right'),
    'refusals-last-shown': ('src/picture/filechoicelist.cpp', 'lines = lines.first(shown);', 'lines = lines.last(shown);', 1,
                            'a shortened message shows the first files of the selection'),
    'tell-before-changed': ('src/picture/filechoicelist.cpp', '    if (!act.done.isEmpty()) {\n        Q_EMIT changed(act.done);\n    }\n    tell(reasons);\n}\n',
                            '    tell(reasons);\n    if (!act.done.isEmpty()) {\n        Q_EMIT changed(act.done);\n    }\n}\n', 1,
                            'an act says what changed before it says what did not'),
    'swap-reason-dropped': ('src/picture/filechoicelist.cpp', '            if (!problem.isEmpty()) {\n                act.reasons', '            if (false) {\n                act.reasons', 1,
                            'a file among several that the layer cannot judge is told of at the swap'),
    'swap-store-failure-dropped': ('src/picture/filechoicelist.cpp', '        choice.swapEyes = swap;\n        QString error;\n        if (Picture::setFileChoice(file.path, choice, &error)) {\n            act.done += file.names;\n        } else {',
                                   '        choice.swapEyes = swap;\n        QString error;\n        if (Picture::setFileChoice(file.path, choice, &error)) {\n            act.done += file.names;\n        } else if (false) {', 1,
                                   'a swap the store does not take is told of'),
    'swap-not-3d-silent': ('src/picture/filechoicelist.cpp', '        if (swap && choice.view == View::Mono) {\n', '        if (swap && choice.view == View::Mono) {\n            continue;\n', 1,
                           'a swap on a file set to "Not 3D" is answered'),
    'view-size-store-failure-dropped': ('src/picture/filechoicelist.cpp', '                act.asAsked.insert(file.path);\n            }\n        } else {', '                act.asAsked.insert(file.path);\n            }\n        } else if (false) {', 1,
                                        'a size of the views the store does not take is told of'),
    'view-size-none-silent': ('src/picture/filechoicelist.cpp', '        if (now == Picture::ViewSize::Unknown) {\n', '        if (now == Picture::ViewSize::Unknown) {\n            continue;\n', 1,
                              'a size of the views chosen for a file that has none (any more) is answered'),
    'view-size-gone': ('src/picture/filechoicelist.cpp', 'if (!QFileInfo::exists(file.path)) {', 'if (false) {', 1,
                       'a file that is gone is told so when the size of its views is chosen'),
    'name-long': ('src/picture/filechoicelist.cpp', '    if (ends.size() > longest) {', '    if (false) {', 1,
                  'a long file name is shortened in the middle: a label cannot break inside a word'),
    'name-whole-characters': ('src/picture/filechoicelist.cpp', '    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, name);\n    QList<qsizetype> ends;\n    while (finder.toNextBoundary() > 0) {\n        ends.append(finder.position());\n    }',
                              '    QList<qsizetype> ends;\n    for (qsizetype end = 1; end <= name.size(); ++end) {\n        ends.append(end);\n    }', 1,
                              'a long file name is shortened between characters as a person sees them'),
    'name-line-break': ('src/picture/filechoicelist.cpp', "            c = QLatin1Char(' ');\n", '', 1, 'a line break in a file name does not break the line of the message'),
    'name-tag': ('src/picture/filechoicelist.cpp', '.replace(QLatin1Char(\'<\'), QStringLiteral("<\\u2060"))', '', 1,
                 'a file name with a tag in it does not turn the message into rich text'),
    'one-file-twice': ('src/picture/filechoicelist.cpp', 'const QString &key = canonical.isEmpty() ? path : canonical;', 'const QString &key = path;', 1,
                       'a picture and a link to it are one file in an act'),
    'link-before-its-picture': ('src/picture/filechoicelist.cpp', '        if (QFileInfo(file.path).isSymLink() && !info.isSymLink()) {', '        if (false) {', 1,
                                'of a picture and a link to it, the picture is written, whichever is selected first'),
    'other-kind': ('src/picture/filechoicelist.cpp', 'return m_video != m_others.contains(file);', 'return m_video;', 1,
                   'a picture among videos, or a video among pictures, is treated as what it is'),
    'video-packing-on-a-picture': ('src/picture/filechoicelist.cpp', 'if (entry.videoOnly && !isVideo(file.path)) {', 'if (false) {', 1,
                                   'a packing only a video has is not given to a picture'),
    'left-out-silent': ('src/picture/filechoicelist.cpp', '        } else if (!keptAsAsked(Picture::fileChoice(file.path))) {', '        } else if (false) {', 1,
                        'an act names every file the program left out of the list'),
    'left-out-as-asked': ('src/picture/filechoicelist.cpp', '        } else if (!keptAsAsked(Picture::fileChoice(file.path))) {', '        } else {', 1,
                          'a file left out that has what the act asks for already ("Automatic", a swap taken back) needs no word'),
    'listed-silent': ('src/picture/filechoicelist.cpp', '        } else if (selected.size() > 1 && !done.contains(file.path) && !act.asAsked.contains(file.path)) {', '        } else if (false) {', 1,
                      'a file of the list that an act left as it was without a reason is told of'),
    'alone-told': ('src/picture/filechoicelist.cpp', 'selected.size() > 1 && ', '', 1,
                   'one file selected alone keeps the answers it has'),
    'packing-gathers-nothing': ('src/picture/filechoicelist.cpp', '    finish(act, goneText(), [](const ActFile &file) { return leftOutReason', '    refresh();\n    if (!act.done.isEmpty()) {\n        Q_EMIT changed(act.done);\n    }\n    tell(act.reasons);\n    return;\n    finish(act, goneText(), [](const ActFile &file) { return leftOutReason', 1,
                    'a packing and "Not 3D" answer for every selected file'),
    'swap-gathers-nothing': ('src/picture/filechoicelist.cpp', '    finish(act, QCoreApplication::translate("Stereo::FileChoiceMenu", "The eyes of %1 were not swapped: the file is not there any more."), [](const ActFile &file) {\n        return QCoreApplication', '    refresh();\n    if (!act.done.isEmpty()) {\n        Q_EMIT changed(act.done);\n    }\n    tell(act.reasons);\n    return;\n'
                             '    finish(act, QCoreApplication::translate("Stereo::FileChoiceMenu", "The eyes of %1 were not swapped: the file is not there any more."), [](const ActFile &file) {\n        return QCoreApplication', 1,
                    'the swap answers for every selected file'),
    'size-gathers-nothing': ('src/picture/filechoicelist.cpp', '    finish(act, QCoreApplication::translate("Stereo::FileChoiceMenu", "The size of the views', '    refresh();\n    if (!act.done.isEmpty()) {\n        Q_EMIT changed(act.done);\n    }\n    tell(act.reasons);\n    return;\n    finish(act, QCoreApplication::translate("Stereo::FileChoiceMenu", "The size of the views', 1,
                    'the size of the views answers for every selected file'),
    'save-gathers-nothing': ('src/picture/filechoicelist.cpp', '    finish(act, goneText(), [this](const ActFile &file) {', '    refresh();\n    if (!act.done.isEmpty()) {\n        Q_EMIT changed(act.done);\n    }\n    tell(act.reasons);\n    return;\n    finish(act, goneText(), [this](const ActFile &file) {', 1,
                    'the save answers for every selected file'),
    'size-as-asked': ('src/picture/filechoicelist.cpp', '                act.asAsked.insert(file.path);\n            }\n        } else {', '            }\n        } else {', 1,
                      'a file whose views have the size asked for already needs no word'),
    'size-damaged-reason': ('src/picture/filechoicelist.cpp', '(pairLeavingViewAside(file.path, &problem), !problem.isEmpty())', 'false', 1,
                            'a damaged picture that is arranged is told as damaged when the size of its views is chosen, not as not arranged'),
    'save-kept-choice-silent': ('src/picture/picturesave.cpp', '    return { true, kept };', '    return { true, {} };', 1,
                                'a save whose kept choice could not be removed says so'),
    'save-choice-not-cleared': ('src/picture/picturesave.cpp', 'if (stereo_policy_set_file_choice(QFile::encodeName(path).constData(), nullptr) != 0) {', 'if (false) {', 1,
                                'the choice is removed once the file carries it'),
    'save-mode': ('src/picture/picturesave.cpp', ' || fchmod(temporary.handle(), source.st_mode & 07777)', '', 1,
                  'the saved file keeps its permissions'),
    # Not here, since no test an ordinary user runs can tell: the read-only check without EPERM (only a file with the
    # immutable attribute gives it, which the superuser sets) and the check with the real user (the same as the effective one
    # in every program that is not set-user-ID).
    'save-large': ('src/picture/picturesave.cpp', '    if (chosen.original.isNull() && !problem.isEmpty())', '    if (false)', 2,
                   'a picture too large for the program is told so at the save'),
    'large-size-from-the-failed-reader': (PICTURE, '    const Extent extent = extentOf(path, reader.format());', '    Extent extent = extentOf(path, reader.format());\n    extent.size = reader.size();', 1,
                                          'the size of a picture not decoded comes from its header, not from the reader that failed'),
    'large-heif-brand': (PICTURE, 'format == "heic" || format == "hej2" || format == "avci"', 'format == "heic"', 1,
                         'the HEIF reader names a file by its brand, and each is told by its boxes'),
    'large-by-name': (PICTURE, 'format.isEmpty() ? QFileInfo(path).suffix().toLatin1().toLower() : format', 'format', 1,
                      'a large WBMP cut short, known by no reader, is told by the size its reader says when asked by its name'),
    'xbm-by-its-ending': (PICTURE, 'named.isValid() || !goesOnAsXbm(file) ? named : QImageReader(path, QByteArrayLiteral("xbm")).size()', 'named', 1,
                          'a large XBM by another name is told by its size too'),
    'xbm-first': (PICTURE, 'named.isValid() || !goesOnAsXbm(file) ? named : QImageReader(path, QByteArrayLiteral("xbm")).size()', 'QImageReader(path, QByteArrayLiteral("xbm")).size()', 1,
                  'a file no reader knows is asked by its own ending before it is asked as an XBM'),
    'xbm-any-header': (PICTURE, '!goesOnAsXbm(file)', 'false', 1, 'a C header whose first lines are two numbers is no picture too large'),
    'xbm-header-by-its-ending': (PICTURE, 'header.format() == "xbm" ? QSize() : header.size()', 'header.size()', 1, 'nor where it is named as an XBM'),
    'xbm-any-array': (PICTURE, '(?:\\s++|/\\*.*?\\*/)*+0[xX])"', ')"', 1, 'an array of other numbers is no XBM: its reader looks for a hexadecimal one'),
    'xbm-no-hot-spot': (PICTURE, '|#define[^\\n]*+\\n)*+', ')*+', 1, 'an XBM may define a hot spot after its size'),
    'large-four-bytes': (PICTURE, 'std::max(32, QImage(1, 1, pixels).depth());', '32;', 1, 'a picture of 16 bits a channel takes eight bytes a pixel'),
    'large-own-depth': (PICTURE, 'std::max(32, QImage(1, 1, pixels).depth());', 'QImage(1, 1, pixels).depth();', 1,
                        'Qt counts at least 32 bits a pixel: a grey, a palette and a one-bit picture are as large as one in colour'),
    'large-minimum-64': (PICTURE, 'std::max(32, QImage(1, 1, pixels).depth());', 'std::max(64, QImage(1, 1, pixels).depth());', 1,
                         'a damaged picture between half the limit and the limit is told as damaged'),
    'large-heif-size': (PICTURE, 'return {heifShownSize(file), ', 'return {header.size(), ', 1, 'a HEIF its reader refuses has its size from its boxes'),
    'large-heif-depth': (PICTURE, 'return {heifShownSize(file), heifSampleBits(file) > 8 ? 64 : 32, 0, true};', 'return {heifShownSize(file), 32, 0, true};', 1, 'a HEIF of more than 8 bits a sample is counted at 64 bits a pixel at least'),
    'large-heif-planes': (PICTURE, 'return {heifShownSize(file), heifSampleBits(file) > 8 ? 64 : 32, 0, true};', 'return {heifShownSize(file), heifSampleBits(file) > 8 ? 64 : 32, heifSampleBits(file) > 8 ? 128 : 64, false};', 1,
                          'a HEIF is not settled by a count measured on some files: a good one in 4:4:4 counts more'),
    'own-heic-no-pixi': (PICTURE, 'return {heifShownSize(file), heifSampleBits(file) > 8 ? 64 : 32, 0, true};', 'return {heifShownSize(file), heifSampleBits(file) > 8 ? 64 : 32, 64, heifSampleBits(file) != 0};', 1,
                         'a HEIF that does not say its depth is not settled by that'),
    'large-jp2-components': (PICTURE, 'std::max(32, components * 32)', '32', 1, 'a JPEG 2000 is counted at 32 bits for every component'),
    'large-avif-depth': (PICTURE, 'return {header.size(), heifSampleBits(file) > 8 ? 64 : 32, 0, true};', 'return {header.size(), 32, 0, true};', 1, 'an AVIF of more than 8 bits a sample is counted at 64 bits a pixel'),
    'large-avif-settled': (PICTURE, 'return {header.size(), heifSampleBits(file) > 8 ? 64 : 32, 0, true};', 'return {header.size(), heifSampleBits(file) > 8 ? 64 : 32, heifSampleBits(file) > 8 ? 64 : 32, false};', 1,
                           'an AVIF is not settled by the size its reader says: the reader takes the picture before its clean aperture'),
    'large-jxl-settled': (PICTURE, '    if (format == "dds") {', '    if (format == "dds" || format == "jxl") {', 1, 'a JPEG XL is not settled by 128 bits a pixel: its frames may be larger than the picture'),
    'large-dds-depth': (PICTURE, 'return {size, 32, 128, false};', 'return {size, 32, 32, false};', 1, 'a DDS, whose reader says no depth, is not told as damaged alone while it may be too large'),
    'large-dds-float': (PICTURE, 'return {size, 32, 128, false};', 'return {size, 32, 64, false};', 1, 'a DDS in floating point takes 128 bits a pixel'),
    'large-eight-bits': (PICTURE, 'return {size, 32, 32, false}; // Exact, 8 bits', 'return {size, 32, 64, false}; // Exact, 8 bits', 1, 'a damaged WebP, of 8 bits a sample always, is told as damaged alone where it fits'),
    'own-mpo-gif': (PICTURE, 'format == "webp" || format == "jps" || format == "mpo" || format == "gif"', 'format == "webp"', 1, 'a GIF, a JPS and an MPO hold 8 bits a sample by their formats'),
    'own-other-most-32': (PICTURE, 'return {size, 32, 0, true};\n}', 'return {size, 32, 32, format == "kra" || format == "ora" || format == "jxl"};\n}', 1, 'an XCF, whose layers may be larger than its canvas, is not told as damaged alone'),
    'large-layered-unsaid': (PICTURE, 'return {size, 32, 0, true};\n}', 'return {size, 32, 32, format != "kra" && format != "ora"};\n}', 1, 'a Krita or an OpenRaster picture, whose size its reader never says, is not told as damaged alone'),
    'large-header-damaged': (PICTURE, 'if (header.supportsOption(QImageIOHandler::Size)', 'if (false && header.supportsOption(QImageIOHandler::Size)', 1, 'a picture whose reader says the size and the depth of its files, and neither of this one, is told as damaged'),
    'header-size-alone': (PICTURE, '    if (header.supportsOption(QImageIOHandler::Size) &&', '    if (!size.isValid() && header.supportsOption(QImageIOHandler::Size) &&', 1, 'nor where the reader still says the size'),
    'own-unlimited-unsettled': (PICTURE, 'const bool either = limit > 0 && (', 'const bool either = (', 1, 'with no limit set a read that failed did not fail for its size'),
    'large-unsaid': (PICTURE, 'return {size, bits, bits, !size.isValid()};', 'return {size, bits, bits, false};', 1, 'a JPEG 2000 whose size nobody says is not told as damaged alone'),
    'pixi-ycgco-re': ('src/picture/heifsize.cpp', '(fields.take(4), fields.take(2)) == 16', 'false', 1, '10 bits that hold 8 (matrix 16) are not taken for a depth'),
    'jp2-offset': ('src/picture/heifsize.cpp', 'samples(left, right, across), samples(top, bottom, down)', 'samples(0, right, across), samples(0, bottom, down)', 1, 'a JPEG 2000 is as large as its area of the grid'),
    'jp2-spacing': ('src/picture/heifsize.cpp', 'samples(left, right, across), samples(top, bottom, down)', 'samples(left, right, 1), samples(top, bottom, 1)', 1, 'a JPEG 2000 whose samples stand two steps apart in the grid has half its sides'),
    'jp2-cut-box': ('src/picture/heifsize.cpp', '        if (type == wanted) {\n            *bodySize = qint64(size) - head;\n            return at + head;\n        }\n        if (size > quint64(end - at)) {\n            return -1;\n        }\n', '        if (size > quint64(end - at)) {\n            return -1;\n        }\n        if (type == wanted) {\n            *bodySize = qint64(size) - head;\n            return at + head;\n        }\n', 1,
                    'a JP2 cut in its codestream still says its size'),
    'heif-cut-meta': ('src/picture/heifsize.cpp', ' && size <= device.size() - at && device.seek(at)', ' && device.seek(at)', 1, 'a HEIF that does not hold its meta box whole says nothing by it'),
    'webp-canvas': (PICTURE, 'if (format == "webp" && !size.isValid()) {', 'if (false) {', 1, 'an animated WebP over the limit, whose reader says no size, is told by its canvas'),
    'webp-canvas-less-one': (PICTURE, 'chunk.constData() + 11) >> 8) + 1', 'chunk.constData() + 11) >> 8)', 1, 'the canvas of a WebP is stored less one'),
    'webp-chunk-cut': (PICTURE, 'return {size, 32, 0, true}; // Unsettled: whether', 'return {size, 32, 32, false}; // Unsettled: whether', 1, 'a WebP cut in the chunk that says its canvas may be a good picture too large'),
    'webp-still': (PICTURE, '} else if (!chunk.startsWith("VP8 ") && !chunk.startsWith("VP8L")) {', '} else {', 1, 'a damaged still WebP is told as damaged'),
    'webp-still-lossless': (PICTURE, ' && !chunk.startsWith("VP8L")', '', 1, 'nor is a damaged still one without loss told either way'),
    'icon-settled': (PICTURE, 'if (format == "ico") {', 'if (false) {', 1, 'an ICO and a CUR say the entry of their directory and take a larger PNG'),
    'gif-first-frame': (PICTURE, 'if (format == "gif") {', 'if (false) {', 1, 'a GIF is as large as its screen, not as its first frame'),
    'gif-no-screen': (PICTURE, 'QSize(width ? width : size.width(), height ? height : size.height())', 'QSize(width, height)', 1, 'a GIF whose screen has no size is as large as its first frame'),
    'rev-jps-mpo-out': (PICTURE, 'format == "webp" || format == "jps" || format == "mpo" || format == "gif"', 'format == "webp" || format == "gif"', 1, 'a JPS and an MPO hold 8 bits a sample by their formats'),
    'rev-size-only-supported': (PICTURE, 'if (header.supportsOption(QImageIOHandler::Size) && header.supportsOption(QImageIOHandler::ImageFormat)) {', 'if (header.supportsOption(QImageIOHandler::Size)) {', 1,
                                'a reader that says no depth of any file (JPEG XL) does not show a damaged header by saying no size'),
    'rev-log-or-more': (PICTURE, 'extent.unsettled             ? QStringLiteral(" or more")', 'false             ? QStringLiteral(" or more")', 1, 'the log says that a least is no most'),
    'gone-tried': ('src/picture/filechoicelist.cpp', '        if (QFileInfo::exists(file.path)) {\n            act.files.append(file);', '        if (true) {\n            act.files.append(file);', 1,
                   'no act is tried on a file that is not there any more, and it is named'),
    'gone-left-out': ('src/picture/filechoicelist.cpp', '        if (!QFileInfo::exists(file.path)) {\n            all.append', '        if (false) {\n            all.append', 1,
                      'a file left out of the list that is not there any more is told so, not as flat'),
    'gone-alone': ('src/picture/filechoicelist.cpp', '} else if (act.gone.contains(file.path)) {', '} else if (selected.size() > 1 && act.gone.contains(file.path)) {', 1,
                   'a file that is not there any more is named when it is selected alone too'),
    'save-damaged-flat': ('src/picture/filechoicelist.cpp', 'shownAsPairForWriting(name, {}, &problem) || !problem.isEmpty();', 'shownAsPairForWriting(name, {}, &problem);', 1,
                          'a damaged picture with nothing kept is not told as flat at the save, by the layer\'s verdict'),
    'listed-all-names': ('src/picture/filechoicelist.cpp', 'if (std::any_of(file.names.cbegin(), file.names.cend(), [&list]', 'if (std::all_of(file.names.cbegin(), file.names.cend(), [&list]', 1,
                         'a file of the list that is also left out by another name is a file of the list'),
    'store-line-break': (PICTURE, "    if (name.contains('\\n') ||", '    if (false && ', 1,
                         'a file whose name holds a line break is told that nothing can be kept for it, and why'),
    'view-size-key': ('src/picture/filechoicelist.cpp', '        question.state = {qint64(state.st_dev), qint64(state.st_ino), qint64(state.st_size), qint64(state.st_mtim.tv_sec), qint64(state.st_mtim.tv_nsec),\n            qint64(state.st_ctim.tv_sec), qint64(state.st_ctim.tv_nsec)};',
                      '        question.state = {0, 0, qint64(state.st_size), 0, 0, 0, 0};', 1,
                      'a file rewritten with other content of the same size is asked again for the size of its views'),
    'view-size-key-path': ('src/picture/filechoicelist.cpp', '    if (question != m_viewSizeAsked) {', '    if (question.state.value(2) != m_viewSizeAsked.state.value(2)) {', 1,
                           'two files of one size do not share the answer for the size of their views'),
    'person-untranslated': (PICTURE, 'QCoreApplication::translate("Stereo::Picture", "The picture could not be read: %1 The file may be damaged.")', 'QStringLiteral("The picture could not be read: %1 The file may be damaged.")', 1,
                            'the reason a picture gives none is a translatable sentence'),
    'save-turned-reason': ('src/picture/picturesave.cpp', '        if (storedTurned(path))', '        if (false)', 1,
                           'a picture stored turned is refused with that reason, not with a parser\'s'),
    'save-eyes': ('src/picture/picturesave.cpp', '                || !equalPixels(chosen.left, actual.left) || !equalPixels(chosen.right, actual.right)))',
                  '                ))', 1, 'the save compares the candidate\'s eyes with those load() shows before it writes the file'),
    'two-grounds': ('src/picture/twopictures.cpp', 'return weight(other) > weight(over) ? other : over;', 'return over;', 1,
                    'a picture with transparency is asked over black and over white, not over one ground'),
    'header-1mib': (PICTURE, 'QByteArray header = file.seek(0) ? file.read(jpeg ? end : std::max<qint64>(end, 1024 * 1024)) : QByteArray();',
                    'QByteArray header = file.seek(0) ? file.read(1024 * 1024) : QByteArray();', 1,
                    'a mark is read from all the marker segments or chunks before the picture data, not the first MiB'),
}


def apply(name, tree):
    path, text, replacement, times, _ = MUTATIONS[name]
    target = os.path.join(tree, path)
    with open(target, encoding='utf-8') as f:
        source = f.read()
    found = source.count(text)
    if found != times:
        print(f'{name}: {path} holds the text {found} times, not {times}', file=sys.stderr)
        sys.exit(2)
    with open(target, 'w', encoding='utf-8') as f:
        f.write(source.replace(text, replacement))


def run(name, source, build):
    tree = os.path.join(build, 'src')
    if os.path.isdir(tree):
        shutil.rmtree(tree)
    shutil.copytree(source, tree, ignore=shutil.ignore_patterns('.git'), symlinks=True)
    apply(name, tree)
    work = os.path.join(build, 'b')
    os.makedirs(work, exist_ok=True)
    with open(os.path.join(build, 'build.log'), 'w') as log:
        if not os.path.exists(os.path.join(work, 'build.ninja')):
            subprocess.run(['cmake', '-G', 'Ninja', tree, '-DBUILD_TESTING=ON', '-DBUILD_EXAMPLES=OFF'], cwd=work, stdout=log,
                           stderr=subprocess.STDOUT, check=True)
        subprocess.run(['ninja', '-j4'], cwd=work, stdout=log, stderr=subprocess.STDOUT, check=True)
    with open(os.path.join(build, 'ctest.log'), 'w') as log:
        result = subprocess.run(['ctest', '-j4', '--output-on-failure', '-R', TESTS], cwd=work, stdout=log, stderr=subprocess.STDOUT)
    print(f'{name} killed' if result.returncode != 0 else f'{name} SURVIVED')
    return 0 if result.returncode != 0 else 1


def main(argv):
    if len(argv) == 2 and argv[1] == 'list':
        for name, (path, _, _, _, rule) in MUTATIONS.items():
            print(f'{name}\t{path}\t{rule}')
        return 0
    if len(argv) == 5 and argv[1] == 'run' and argv[2] in MUTATIONS:
        return run(argv[2], argv[3], argv[4])
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
