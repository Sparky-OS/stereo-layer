#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
"""tools/enter-translations.py on a small batch made here: it enters it, and refuses each planted fault with nothing written;
and the layer's own catalogues: each that has an entry with number forms has the rule for as many in its header.

  entertranslations.py [TOOL [PO_DIR]]      exit 0 where every case holds
"""
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile

TREE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(TREE, 'tools', 'enter-translations.py')
PO = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else os.path.join(TREE, 'po')
RULE = {'de': '"Plural-Forms: nplurals=2; plural=(n != 1);\\n"\n',
        'pl': '"Plural-Forms: nplurals=3; plural=(n==1 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);\\n"\n'}
HEAD = 'msgid ""\nmsgstr ""\n"X-Qt-Contexts: true\\n"\n'
SENTENCES = [('First.', False, 10), ('Say "%1" to %2.', False, 20), ('%n files.', True, 30), ('Last.', False, 40)]
SOURCE = HEAD + ''.join(f'\n#: src/a.cpp:{line}\nmsgctxt "Part|"\nmsgid {json.dumps(text)}\n' + (f'msgid_plural {json.dumps(text)}\nmsgstr[0] ""\n' if forms else 'msgstr ""\n')
                        for text, forms, line in SENTENCES)
CATALOGUE = HEAD + '\nmsgctxt "Part|"\nmsgid "First."\nmsgstr "Erste."\n\nmsgctxt "Part|"\nmsgid "Last."\nmsgstr "Letzte."\n'
ENGLISH = {'a': {'part': 'Part', 'english': SENTENCES[1][0], 'number forms': False}, 'b': {'part': 'Part', 'english': SENTENCES[2][0], 'number forms': True}}
TEXTS = {'de': {'a': 'Sag „%2“ \\ "%1".', 'b': ['%n Datei.', '%n Dateien.']}, 'pl': {'a': '%2 "%1"', 'b': ['%n plik.', '%n pliki.', '%n plików.']}}
WANTED = HEAD + RULE['de'] + '\nmsgctxt "Part|"\nmsgid "First."\nmsgstr "Erste."\n\nmsgctxt "Part|"\nmsgid "Say \\"%1\\" to %2."\nmsgstr "Sag „%2“ \\\\ \\"%1\\"."\n' \
    '\nmsgctxt "Part|"\nmsgid "%n files."\nmsgid_plural "%n files."\nmsgstr[0] "%n Datei."\nmsgstr[1] "%n Dateien."\n\nmsgctxt "Part|"\nmsgid "Last."\nmsgstr "Letzte."\n'


def batch(change=lambda english, texts: None, spoil=lambda folder: None, twice=False):
    """(exit status, what it said, the catalogues before and after, the folder's catalogue of German)"""
    with tempfile.TemporaryDirectory() as folder:
        english, texts = json.loads(json.dumps(ENGLISH)), json.loads(json.dumps(TEXTS))
        change(english, texts)
        at = lambda *names: os.path.join(folder, *names)
        write = lambda path, text: (os.makedirs(os.path.dirname(path), exist_ok=True), open(path, 'w', encoding='utf-8').write(text))
        write(at('en.json'), json.dumps(english))
        write(at('source.po'), SOURCE)
        for language in ('de', 'pl'):
            write(at('po', language, 'stereo-layer_qt.po'), CATALOGUE.replace(HEAD, HEAD + RULE[language]))
            write(at('reviewed', language + '.json'), json.dumps(texts[language], ensure_ascii=False))
        sums = lambda: write(at('reviewed', 'SHA256SUMS'), ''.join(f'{hashlib.sha256(open(at("reviewed", l + ".json"), "rb").read()).hexdigest()}  {l}.json\n' for l in ('de', 'pl')))
        sums()
        spoil(lambda path, text=None, resum=False: (text is not None and write(at(path), text), resum and sums(), open(at(path), encoding='utf-8').read())[-1])
        command = [sys.executable, '-I', TOOL, at('en.json'), at('reviewed'), at('source.po'), at('po')]
        read = lambda: [open(at('po', l, 'stereo-layer_qt.po'), encoding='utf-8').read() for l in ('de', 'pl')]
        if twice:
            subprocess.run(command, capture_output=True, check=True)
        before = read()
        done = subprocess.run(command, capture_output=True, text=True)
        return done.returncode, (done.stdout + done.stderr).strip(), before, read()


failed = 0


def case(name, holds, said):
    global failed
    failed += not holds
    print(f'{"PASS" if holds else "FAIL"}  {name}: {said.splitlines()[-1] if said else ""}')


status, said, before, after = batch()
case('a good batch is entered, byte for byte and in the order of the source', status == 0 and after[0] == WANTED, said)


def refused(name, words, **how):
    status, said, before, after = batch(**how)
    case(name, status == 1 and words in said and before == after, said)


refused('a text changed after its sum was taken', 'the sum of de.json', spoil=lambda f: f('reviewed/de.json', f('reviewed/de.json').replace('Sag', 'Sagt')))
refused('an English that differs by one byte', 'the source has no such sentence', change=lambda e, t: e['a'].update(english='Say "%1" to %2'))
refused('a dropped %1', "placeholders are not the English's", change=lambda e, t: t['pl'].update(a='%2'))
refused('a %n dropped from one form', "placeholders are not the English's", change=lambda e, t: t['pl']['b'].__setitem__(2, 'plików'))
refused('a batch entered twice', 'is in the catalogue already', twice=True)
refused('a key twice in one file', 'the key a is there twice', spoil=lambda f: f('reviewed/de.json', f('reviewed/de.json')[:-1] + ', "a": "%1 %2"}', True))
refused('a sentence twice in the batch', 'the batch has a sentence twice', change=lambda e, t: (e.update(c=e['a']), [t[l].update(c=t[l]['a']) for l in t]))
refused('a key that is missing', 'b is missing', change=lambda e, t: t['de'].pop('b'))
refused('a key that is nobody\'s', 'c is no key of the batch', change=lambda e, t: t['de'].update(c='x'))
refused('two number forms in Polish', 'b is not 3 text(s)', change=lambda e, t: t['pl']['b'].pop())
refused('one text where the source has number forms', 'b is not 2 text(s)', change=lambda e, t: t['de'].update(b='%n'))
refused('number forms the source does not have', 'number forms are False in the source', change=lambda e, t: e['a'].update({'number forms': True}))
refused('a line break in a text', 'has a control character', change=lambda e, t: t['de'].update(a='%1\n%2'))
refused('a language without reviewed texts', 'fr: no reviewed texts', spoil=lambda f: f('po/fr/stereo-layer_qt.po', CATALOGUE))
refused('a header without the rule', 'po/pl/stereo-layer_qt.po: its header has no Plural-Forms line; the line it needs is ' + RULE['pl'].strip(),
        spoil=lambda f: f('po/pl/stereo-layer_qt.po', CATALOGUE))
refused('a header with the rule of another count', 'its header says nplurals=2, and an entry has 3 number form(s)', spoil=lambda f: f('po/pl/stereo-layer_qt.po', CATALOGUE.replace(HEAD, HEAD + RULE['de'])))


def rules(name, status, words, change=lambda text: text):
    """--check on a copy of the layer's catalogues, Polish changed"""
    with tempfile.TemporaryDirectory() as folder:
        for language in os.listdir(PO):
            text = open(os.path.join(PO, language, 'stereo-layer_qt.po'), encoding='utf-8').read()
            os.makedirs(os.path.join(folder, language))
            open(os.path.join(folder, language, 'stereo-layer_qt.po'), 'w', encoding='utf-8').write(change(text) if language == 'pl' else text)
        done = subprocess.run([sys.executable, '-I', TOOL, '--check', folder], capture_output=True, text=True)
        said = (done.stdout + done.stderr).strip()
        case(name, done.returncode == status and words in said, said)


rules('the layer\'s own catalogues have the rule', 0, 'each with its rule in the header')
rules('the layer\'s Polish with nplurals=2', 1, 'says nplurals=2, and an entry has 3 number form(s)', lambda text: text.replace('nplurals=3;', 'nplurals=2;'))
rules('the layer\'s Polish without the line', 1, 'pl/stereo-layer_qt.po: its header has no Plural-Forms line', lambda text: re.sub('"Plural-Forms.*\n', '', text))
print(f'VERDICT: {"FAIL" if failed else "PASS"} ({failed} of 20 cases fail)')
sys.exit(failed != 0)
