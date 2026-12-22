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
    'per-file-swap': ('src/picture/filechoicelist.cpp',
                      '        if (swap && (choice.view == View::Mono || !shownAsPairForWriting(file, choice, &problem))) {', '        if (false) {', 1,
                      'the swap goes only into the files shown as pairs'),
    'save-asked-at-opening': ('src/picture/filechoicelist.cpp', '            if (Picture::hasFileChoice(file)) {\n                m_keepers', '            QString problem;\n            if (Picture::hasFileChoice(file) && corrects(file, &problem)) {\n                m_keepers', 1,
                              'whether the save is offered is the store\'s answer: no file is opened for it when the menu opens'),
    'view-size-once': ('src/picture/filechoicelist.cpp', '    if (question != m_viewSizeAsked) {', '    if (true) {', 1,
                       'the size of the views is asked of a file once for as long as it and its choice stay'),
    'save-silent-flat': ('src/picture/filechoicelist.cpp', '            result = {false,\n                !problem', '            if (problem.isEmpty()) { continue; }\n            result = {false,\n                !problem', 1,
                         'a file whose correction corrects nothing is told so when the save is chosen'),
    'save-silent-alone': ('src/picture/filechoicelist.cpp', '            reasons.append(\n                QCoreApplication', '            if (m_files.size() > 1) reasons.append(\n                QCoreApplication', 1,
                          'one file selected alone gets the reason as one of several does'),
    'refusals-one-dropped': ('src/picture/filechoicelist.cpp', '    QStringList lines = reasons;', '    QStringList lines = reasons.size() > 1 ? reasons.mid(1) : reasons;', 1,
                             'every refusal of one act is in the act\'s message'),
    'refusals-one-by-one': ('src/picture/filechoicelist.cpp', "    Q_EMIT failed(lines.join(QLatin1Char('\\n')));", '    for (const QString &line : std::as_const(lines)) {\n        Q_EMIT failed(line);\n    }', 1,
                            'one act gives one message: a message bar shows one at a time'),
    'refusals-rest-unsaid': ('src/picture/filechoicelist.cpp', '        lines = reasons.first(shown);\n        lines.append(', '        lines = reasons.first(shown);\n        (void)(', 1,
                             'a shortened message says how many files it leaves out'),
    'save-cleared-silent': ('src/picture/filechoicelist.cpp', '            if (keepers.contains(file)) {', '            if (false) {', 1,
                            'a file whose choice was cleared since the save was offered is told of'),
    'save-read-only': ('src/picture/picturesave.cpp', '    if (faccessat(', '    if (false && faccessat(', 1,
                       'a file the person made read-only is not replaced by the save'),
    'save-unreadable': (PICTURE, '    if (file.isOpen() && !head', '    if (!head', 1,
                        'a file that cannot be read is told that, not that it has another format'),
    'view-size-key': ('src/picture/filechoicelist.cpp', '        question.state = {qint64(state.st_dev), qint64(state.st_ino), qint64(state.st_size), qint64(state.st_mtim.tv_sec), qint64(state.st_mtim.tv_nsec),\n            qint64(state.st_ctim.tv_sec), qint64(state.st_ctim.tv_nsec)};',
                      '        question.state = {0, 0, qint64(state.st_size), 0, 0, 0, 0};', 1,
                      'a file rewritten with other content of the same size is asked again for the size of its views'),
    'view-size-key-path': ('src/picture/filechoicelist.cpp', '    if (question != m_viewSizeAsked) {', '    if (question.state.value(2) != m_viewSizeAsked.state.value(2)) {', 1,
                           'two files of one size do not share the answer for the size of their views'),
    'person-untranslated': (PICTURE, 'QCoreApplication::translate("Stereo::Picture", "The picture could not be read: %1 The file may be damaged.")', 'QStringLiteral("The picture could not be read: %1 The file may be damaged.")', 1,
                            'the reason a picture gives none is a translatable sentence'),
    'save-format-first': ('src/picture/filechoicelist.cpp', '!carriesMark(file) || corrects(file, &problem)', 'corrects(file, &problem)', 1,
                          'a file of a format no mark goes into is told that, before anything is decoded'),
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
