"""pack_maps.py <NMTEG_Maps.ctr> <MapCache.ini> <map folder> [more folders]: makes the archive with the maps that we ship.
It lies beside the game (NMTEG64\\NMTEG_Maps.ctr), the original game and Contra both read it. A map folder holds <name>.map and
the picture <name>.tga and is called <name>. MapCache.ini is the one that the game wrote into the documents folder when it saw
these maps: the check sum, the start places and the oil come from there. Only maps whose authors have agreed."""
import os, re, struct, sys


def quoted(data):
    return ''.join(chr(b) if chr(b).isalnum() and b < 128 else '_%02X' % b for b in data)


def unquoted(text):
    return re.sub('_([0-9A-Fa-f]{2})', lambda m: chr(int(m[1], 16)), text)


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    seen = {}
    for head, body in re.findall(r'^MapCache (\S+)\r?\n(.*?)^END', open(sys.argv[2], encoding='latin1').read(), re.S | re.M):
        seen[unquoted(head).lower().split('\\')[-1]] = body
    files, cache = {}, '; The maps in NMTEG_Maps.ctr, made by pack_maps.py\n'
    for folder in sys.argv[3:]:
        name = os.path.basename(os.path.normpath(folder))
        data = open(os.path.join(folder, name + '.map'), 'rb').read()
        body = seen.get(name.lower() + '.map') or sys.exit('not in the MapCache.ini: ' + name)
        if int(re.search(r'fileSize = (\d+)', body)[1]) != len(data):
            sys.exit('the MapCache.ini belongs to another version of the map: ' + name)
        body = re.sub(r'isOfficial = \w+', 'isOfficial = yes', body)
        body = re.sub(r'nameLookupTag =.*', 'displayName = ' + quoted(name.encode('utf-16le')), body)
        cache += '\nMapCache %s\n%sEND\n' % (quoted(('maps\\%s\\%s.map' % (name, name)).lower().encode('ascii')), body)
        for leaf in sorted(os.listdir(folder)):
            files['Maps\\%s\\%s' % (name, leaf)] = open(os.path.join(folder, leaf), 'rb').read()
    files['Maps\\MapCacheNMTEG.ini'] = cache.replace('\r', '').replace('\n', '\r\n').encode('ascii')
    start = 16 + sum(9 + len(name) for name in files)
    table, offset = b'', start
    for name, data in files.items():
        table += struct.pack('>II', offset, len(data)) + name.encode('ascii') + b'\0'
        offset += len(data)
    with open(sys.argv[1], 'wb') as out:
        out.write(b'BIGF' + struct.pack('<I', offset) + struct.pack('>II', len(files), start) + table + b''.join(files.values()))
    print(sys.argv[1], len(files), 'files', offset, 'bytes')


if __name__ == '__main__':
    main()
