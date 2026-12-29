"""pack_shaders.py <Shaders.dat> <ShaderCache folder> [more folders]: makes the file of ready shaders that lies beside the game.
The folders are filled by the game itself (<user data>\\ShaderCache). Broken files and files of another format are left out.
See "Shader cache" in Core/Libraries/Source/WWVegas/WW3D2/Backend/DX12/dx12device.cpp for the format."""
import glob, os, struct, sys

VERSION = 2
HEADER = struct.Struct('<8sIIQQIIQ')


def checksum(data):
    a = 0xcbf29ce484222325
    for byte in data:
        a = ((a ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return a


def main():
    entries = {}
    for folder in sys.argv[2:]:
        for name in sorted(glob.glob(os.path.join(folder, '*.dxbc'))):
            data = open(name, 'rb').read()
            if len(data) <= HEADER.size:
                continue
            magic, version, size, key0, key1, _, length, check = HEADER.unpack_from(data)
            code = data[HEADER.size:]
            if magic != b'DX12SHC\0' or version != VERSION or size != HEADER.size or length != len(code) or check != checksum(code):
                print('left out:', name)
                continue
            entries[key0, key1] = data
    if not entries:
        sys.exit('no shaders of this format')
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<8sII', b'DX12PACK', VERSION, len(entries)))
        for key in sorted(entries):
            out.write(entries[key])
    print('%d shaders, %d bytes' % (len(entries), os.path.getsize(sys.argv[1])))


main()
