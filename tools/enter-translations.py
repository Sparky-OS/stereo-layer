#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
"""Enters a batch of reviewed translations into the layer's catalogues (po/LANG/stereo-layer_qt.po), byte for byte (row 1373).

  enter-translations.py EN.json REVIEWED SOURCE.po PO_DIR           checks everything, then writes the catalogues
  enter-translations.py --read EN.json PO_FILE LANG OUT.json        reads a language's texts back out of a PO file
  enter-translations.py --check PO_DIR                              every catalogue's header has the rule its number forms need

EN.json      {key: {"part": context, "english": text, "number forms": true or false, ...}}
REVIEWED     LANG.json for every folder of PO_DIR, {key: text, or the list of number forms in Qt's order}, with SHA256SUMS
SOURCE.po    the source's own sentences, made from the source as it stands:
               lupdate -extensions cpp,h,qml -locations absolute -no-obsolete src -ts all.ts; lconvert -i all.ts -o all.po -of po

Nothing is written, and the exit status is 1, where a sum differs or a file has none; a key is there twice, is missing or is
nobody's; an English text is not the source's, to the byte; the source has number forms where the batch has none, or the other
way round, or a language does not have as many as Qt gives it; a text's placeholders are not the English's; a text has a line
break, a tab or another control character; a catalogue already has the entry; or an entry has number forms and the header of
its catalogue has no Plural-Forms line for as many (msgfmt --check, which src/gtk runs on the same files, refuses that). A new entry goes after the entry of its context
that stands nearest before it in the source file, else before the nearest behind it, else after the last of its context.
"""
import collections
import hashlib
import json
import os
import re
import sys

NAME = 'stereo-layer_qt.po'
# gettext's rule for each language, with as many forms as Qt has (Qt's "Translation Rules for Plural Forms"); a language that is not here is refused
ONE, NOT_ONE, OVER_ONE = 'nplurals=1; plural=0;', 'nplurals=2; plural=(n != 1);', 'nplurals=2; plural=(n > 1);'
RULES = {'de': NOT_ONE, 'es': NOT_ONE, 'fr': OVER_ONE, 'ja': ONE, 'ko': ONE, 'pt_BR': OVER_ONE, 'zh_CN': ONE, 'zh_TW': ONE,
         'pl': 'nplurals=3; plural=(n==1 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);'}
FORMS = {language: int(re.match(r'nplurals=(\d+);', rule).group(1)) for language, rule in RULES.items()}


class Refused(Exception):
    pass


def once(pairs):
    out = {}
    for key, value in pairs:
        if key in out:
            raise Refused(f'the key {key} is there twice')
        out[key] = value
    return out


def load(path):
    try:
        with open(path, encoding='utf-8', newline='') as file:
            return json.load(file, object_pairs_hook=once)
    except Refused as why:
        raise Refused(f'{path}: {why}')


def quoted(text):
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"') + '"'


def unquoted(text):
    return re.sub(r'\\(.)', lambda m: {'n': '\n', 't': '\t', 'r': '\r'}.get(m.group(1), m.group(1)), text)


def entries(text):
    """The entries of a PO file: {'context', 'english', 'plural', 'texts', 'where': (file, line), 'start', 'end' (lines)}"""
    lines = text.split('\n')
    out, fields, key, where, start = [], {}, None, None, 0
    for number, line in enumerate(lines + ['']):
        if not line.strip():
            if fields.get('msgid'):
                forms = [k for k in fields if k.startswith('msgstr')]
                out.append({'context': fields.get('msgctxt', '').split('|')[0], 'english': fields['msgid'], 'plural': 'msgid_plural' in fields,
                            'texts': [fields[k] for k in forms], 'where': where, 'start': start, 'end': number})
            fields, key, where, start = {}, None, None, number + 1
            continue
        location = re.match(r'#: (\S+):(\d+)', line)
        if location and not where:
            where = (os.path.basename(location.group(1)), int(location.group(2)))
        found = re.match(r'(msgctxt|msgid|msgid_plural|msgstr(?:\[\d+\])?) "(.*)"$', line)
        if found:
            key = found.group(1)
            fields[key] = unquoted(found.group(2))
        elif line.startswith('"') and key:
            fields[key] += unquoted(line[1:-1])
    return out


def forms_in_header(text):
    """The nplurals of a catalogue's Plural-Forms line, or None"""
    found = re.search(r'^"Plural-Forms: *nplurals=(\d+); *plural=[^"]+;\\n"$', text.split('\n\n')[0], re.M)
    return int(found.group(1)) if found else None


def lacks_rule(path, language, said, forms):
    """The fault of a catalogue whose header does not have the rule for so many forms, or None"""
    if said == forms:
        return None
    line = f'"Plural-Forms: {RULES[language]}\\n"' if FORMS.get(language) == forms else f'"Plural-Forms: nplurals={forms}; plural=...;\\n"'
    return f'{path}: its header ' + (f'says nplurals={said}, and an entry has {forms} number form(s)' if said else 'has no Plural-Forms line') + f'; the line it needs is {line}'


def rules_checked(po_dir):
    """(catalogues, entries with number forms), or Refused with every fault"""
    faults, count, languages = [], 0, sorted(os.listdir(po_dir))
    for language in languages:
        path = os.path.join(po_dir, language, NAME)
        with open(path, encoding='utf-8', newline='') as file:
            text = file.read()
        for entry in entries(text):
            if entry['plural']:
                count += 1
                fault = lacks_rule(path, language, forms_in_header(text), len(entry['texts']))
                if fault:
                    faults.append(f'{fault} ({entry["english"][:40]!r})')
    if faults:
        raise Refused('\n'.join(faults))
    return len(languages), count


def placeholders(text):
    return collections.Counter(re.findall(r'%(?:L?\d+|Ln|n)', text))


def checked(english_file, reviewed, source_file, po_dir):
    """{language: new text of its catalogue}, or Refused with every fault"""
    faults = []
    english = load(english_file)
    with open(source_file, encoding='utf-8', newline='') as file:
        source = {(e['context'], e['english']): e for e in entries(file.read())}
    languages = sorted(os.listdir(po_dir))
    sums = {}
    with open(os.path.join(reviewed, 'SHA256SUMS'), encoding='utf-8') as file:
        for line in file:
            value, name = line.split(maxsplit=1)
            sums[os.path.basename(name.strip().lstrip('*'))] = value
    for key, item in english.items():
        entry = source.get((item['part'], item['english']))
        if not entry:
            faults.append(f'{key}: the source has no such sentence in {item["part"]}: {item["english"][:60]!r}')
        elif entry['plural'] != item['number forms']:
            faults.append(f'{key}: number forms are {entry["plural"]} in the source and {item["number forms"]} in the batch')
    pairs = collections.Counter((item['part'], item['english']) for item in english.values())
    faults += [f'the batch has a sentence twice: {pair[1][:60]!r}' for pair, count in pairs.items() if count > 1]
    if faults:
        raise Refused('\n'.join(faults))
    order = sorted(english, key=lambda key: source[(english[key]['part'], english[key]['english'])]['where'])
    written = {}
    for language in languages:
        path = os.path.join(reviewed, language + '.json')
        if language not in FORMS or not os.path.exists(path):
            faults.append(f'{language}: ' + ('no reviewed texts' if language in FORMS else 'how many number forms it has is not known here'))
            continue
        with open(path, 'rb') as file:
            if hashlib.sha256(file.read()).hexdigest() != sums.get(language + '.json'):
                faults.append(f'{language}: the sum of {language}.json is not the one in SHA256SUMS')
                continue
        try:
            texts = load(path)
        except Refused as why:
            faults.append(str(why))
            continue
        faults += [f'{language}: {key} is {"missing" if key in english else "no key of the batch"}' for key in sorted(set(english) ^ set(texts))]
        with open(os.path.join(po_dir, language, NAME), encoding='utf-8', newline='') as file:
            catalogue = file.read()
        if any(item['number forms'] for item in english.values()):
            fault = lacks_rule(os.path.join(po_dir, language, NAME), language, forms_in_header(catalogue), FORMS[language])
            faults += [fault] if fault else []
        for key in order:
            if key not in texts:
                continue
            item, text = english[key], texts[key]
            forms = text if item['number forms'] else [text]
            if not isinstance(forms, list) or not all(isinstance(form, str) and form.strip() for form in forms) \
                    or item['number forms'] and len(forms) != FORMS[language]:
                faults.append(f'{language}: {key} is not {FORMS[language] if item["number forms"] else "one"} text(s)')
                continue
            if any(placeholders(form) != placeholders(item['english']) for form in forms):
                faults.append(f'{language}: {key}: its placeholders are not the English\'s')
            if any(ord(char) < 32 or ord(char) == 127 for form in forms for char in form):
                faults.append(f'{language}: {key} has a control character')
            present = entries(catalogue)
            if any((e['context'], e['english']) == (item['part'], item['english']) for e in present):
                faults.append(f'{language}: {key} is in the catalogue already')
                continue
            place = source[(item['part'], item['english'])]['where']
            known = [(source[(e['context'], e['english'])]['where'], e) for e in present if e['context'] == item['part'] and (e['context'], e['english']) in source]
            before = [pair for pair in known if pair[0][0] == place[0] and pair[0] < place]
            behind = [pair for pair in known if pair[0][0] == place[0] and pair[0] > place]
            if before:
                at = max(before, key=lambda pair: pair[0])[1]['end']
            elif behind:
                at = min(behind, key=lambda pair: pair[0])[1]['start'] - 1
            else:
                at = ([e for e in present if e['context'] == item['part']] or present)[-1]['end']
            lines = catalogue.split('\n')
            entry = [f'msgctxt {quoted(item["part"] + "|")}', f'msgid {quoted(item["english"])}']
            if item['number forms']:
                entry += [f'msgid_plural {quoted(item["english"])}'] + [f'msgstr[{n}] {quoted(form)}' for n, form in enumerate(forms)]
            else:
                entry += [f'msgstr {quoted(forms[0])}']
            catalogue = '\n'.join(lines[:at] + [''] + entry + lines[at:])
        written[language] = catalogue
    if faults:
        raise Refused('\n'.join(faults))
    return written


def main():
    arguments = sys.argv[1:]
    try:
        if len(arguments) == 5 and arguments[0] == '--read':
            english, language = load(arguments[1]), arguments[3]
            with open(arguments[2], encoding='utf-8', newline='') as file:
                present = {(e['context'], e['english']): e['texts'] for e in entries(file.read())}
            out = {}
            for key, item in english.items():
                texts = present.get((item['part'], item['english']))
                if not texts:
                    raise Refused(f'{language}: {key} is not in {arguments[2]}')
                out[key] = texts if item['number forms'] else texts[0]
            with open(arguments[4], 'w', encoding='utf-8') as file:
                json.dump(out, file, ensure_ascii=False, indent=1)
            return 0
        if len(arguments) == 2 and arguments[0] == '--check':
            print('%d catalogues, %d entries with number forms, each with its rule in the header' % rules_checked(arguments[1]))
            return 0
        if len(arguments) != 4:
            print(__doc__, file=sys.stderr)
            return 2
        written = checked(*arguments)
        for language, text in written.items():
            with open(os.path.join(arguments[3], language, NAME), 'w', encoding='utf-8', newline='') as file:
                file.write(text)
        print(f'{len(load(arguments[0]))} sentences entered in {len(written)} languages: {" ".join(written)}')
        return 0
    except Refused as why:
        print(f'refused{"" if arguments[0].startswith("--") else ", nothing written"}:\n{why}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
