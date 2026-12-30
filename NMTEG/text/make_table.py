"""make_table.py : writes Core/GameEngine/Source/GameClient/RussianTextFixes.inl from russian-text-fixes.tsv.

The columns of the list are label, wrong text, right text; "\\n" is a line break, a line without label is a message of a map
(map.str), which is found by its text alone. The wrong text is the one after GameTextManager::stripSpaces.
The script stops when a format code, a hot key or the number of lines would change, except for the labels in ALLOWED."""
import io, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'Core', 'GameEngine', 'Source', 'GameClient', 'RussianTextFixes.inl')
ALLOWED = {
    'GUI:ChallengeLossText',                        # the name of the general was missing
    'CONTROLBAR:UpgradeAmericaExosceletons',        # Cyrillic letter as hot key
    'CONTROLBAR:ConstructChinaVehicleNukeLauncher', # "[N&]" had no hot key
    'TOOLTIP:BattleHonorApocalypse',                # empty line in the middle of a sentence
}

def unescape(s):
    return re.sub(r'\\(.)', lambda m: '\n' if m[1] == 'n' else '\t' if m[1] == 't' else m[1], s)

def literal(s):
    out, hexed = 'L"', False
    for c in s:
        if c in '\n\t"\\':
            out += {'\n': '\\n', '\t': '\\t', '"': '\\"', '\\': '\\\\'}[c]; hexed = False
        elif 32 <= ord(c) < 127:
            if hexed and c in '0123456789abcdefABCDEF':
                out += '" L"'
            out += c; hexed = False
        else:
            out += '\\x%04X' % ord(c); hexed = True
    return out + '"'

def codes(s):
    return re.findall(r'%[-+0 #]*\d*(?:\.\d+)?(?:ll|l|h)?[a-zA-Z%]', s)

def keys(s):
    return [c.lower() for c in re.findall('&(.)', s)]

def stripped(s):
    s = re.sub(r' *([\n\t]) *', r'\1', s)
    return re.sub(' +', ' ', s).strip(' ')

rows, seen, errors = [], set(), []
for number, line in enumerate(io.open(os.path.join(HERE, 'russian-text-fixes.tsv'), encoding='utf-8').read().splitlines(), 1):
    if not line or line.startswith('#'):
        continue
    label, wrong, right = [unescape(c) for c in line.split('\t')]
    if (label.lower(), wrong) in seen or wrong == right or stripped(right) != right or stripped(wrong) != wrong:
        errors.append((number, label, 'twice, without effect or with needless spaces'))
    seen.add((label.lower(), wrong))
    if label not in ALLOWED and (codes(wrong) != codes(right) or keys(wrong) != keys(right) or wrong.count('\n') != right.count('\n')):
        errors.append((number, label, 'format codes, hot key or lines differ'))
    rows.append((label, wrong, right))
if errors:
    sys.exit('\n'.join(map(str, errors)))

text = '''// Made by NMTEG/text/make_table.py from NMTEG/text/russian-text-fixes.tsv. Change the list, not this file.
// Corrections of the Russian texts of Zero Hour (Siberian Studio) and Contra, see GameTextManager::applyRussianTextFixes.

'''
for name, comment, part in (
        ('s_russianTextCorrections', '', [r for r in rows if r[0]]),
        ('s_russianMapTexts', '\t// messages in the map.str of a map: found by the text alone, the label is not used\n', [r for r in rows if not r[0]])):
    text += '\tconst RussianTextFix %s[] =\n\t{\n%s' % (name, comment)
    for label, wrong, right in part:
        text += '\t\t{ %s, %s, %s },\n' % ('"%s"' % label if label else 'nullptr', literal(wrong), literal(right))
    text += '\t};\n\n'
with open(OUT, 'wb') as f:
    f.write(text.rstrip('\n').replace('\n', '\r\n').encode('ascii') + b'\r\n')
print('%d corrections, %d messages of maps' % (sum(1 for r in rows if r[0]), sum(1 for r in rows if not r[0])))
