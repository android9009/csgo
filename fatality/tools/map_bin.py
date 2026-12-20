#!/usr/bin/env python3
"""map_bin.py — маппер дампов UNPK (.bin) в запускаемые .dll.

Формат дампа (UNPK):
  [0x00..0x20)  заголовок: 'UNPK', u32 ver=1, u32 count, u320, u64 total_size
  [0x20..)      регионы подряд (смещения в таблице)
  [EOF-256..)   count записей по 32 байта: {u64 region_va, u64 file_off,
                u64 size, u64 flags}
  flags: 0 = чистый PE, 2 = PE c TLS, 3 = сырой дамп-обёртка (.dump)

Регион-обёртка (.dump): синтетический PE (nsec=1, секция .dump RWX,
entry_rva=0x1000, ImageBase = VA региона, все директории пусты) — контент =
сырой образ модуля (код+данные, self-relocating/protector — импорты не нужны).

Использование:
  map_bin.py dump.bin --list
  map_bin.py dump.bin -o out.dll            # авто-выбор региона с fatality
  map_bin.py dump.bin --region 5 -o out.dll
  map_bin.py dump.bin --all -d outdir/
  map_bin.py dump.bin --region 5 --base 0x180000000 -o out.dll  # ребейс
                                                            # (скан указателей)
"""
import argparse
import os
import struct
import sys

MAGIC = b'UNPK'


def parse_unpk(path):
    d = open(path, 'rb').read()
    n = len(d)
    if n < 0x20 or d[:4] != MAGIC:
        sys.exit('не UNPK-дамп: magic=%r' % d[:4])
    ver, count, _zero = struct.unpack_from('<III', d, 4)
    total, = struct.unpack_from('<Q', d, 16)
    if count <= 0 or count > 64:
        sys.exit('битый count=%d' % count)
    recs = []
    for k in range(count):
        o = n - 256 + k * 32
        if o + 32 > n - (count - k) * 32 + 32:
            pass
        va, off, size, flags = struct.unpack_from('<QQQQ', d, o)
        recs.append(dict(va=va, off=off, size=size, flags=flags))
    # спан региона = следующий off − свой (последний: EOF-256 − off)
    for i, r in enumerate(recs):
        end = recs[i + 1]['off'] if i + 1 < len(recs) else n - 256
        r['span'] = end - r['off']
        if r['span'] <= 0 or r['off'] + r['span'] > n:
            sys.exit('регион %d: битые границы off=%#x span=%#x'
                     % (i, r['off'], r['span']))
    return dict(d=d, ver=ver, count=count, total=total, recs=recs)


def pe_info(d, off):
    """Вернуть dict с полями PE или None."""
    if off + 0x40 > len(d) or d[off:off + 2] != b'MZ':
        return None
    e, = struct.unpack_from('<I', d, off + 0x3C)
    if not (0 < e < 0x400) or off + e + 24 > len(d):
        return None
    if d[off + e:off + e + 4] != b'PE\x00\x00':
        return None
    base = off + e
    mach, nsec, _ts, _ps, _ns, osz, fchars = struct.unpack_from(
        '<HHIIIHH', d, base + 4)
    opt = base + 24
    magic, = struct.unpack_from('<H', d, opt)
    if magic != 0x20b:
        return dict(pe32=True, mach=mach, nsec=nsec, chars=fchars)
    entry, = struct.unpack_from('<I', d, opt + 16)
    ib, = struct.unpack_from('<Q', d, opt + 24)
    szimg, szhdr = struct.unpack_from('<II', d, opt + 56)
    sub, = struct.unpack_from('<H', d, opt + 68)
    dllch, = struct.unpack_from('<H', d, opt + 70)
    secs = []
    sec = opt + osz
    for i in range(nsec):
        s = sec + i * 40
        if s + 40 > len(d):
            break
        name = d[s:s + 8].rstrip(b'\x00').decode('latin1')
        vsz, va, rsz, raw = struct.unpack_from('<IIII', d, s + 8)
        schars, = struct.unpack_from('<I', d, s + 36)
        secs.append(dict(name=name, va=va, vsz=vsz, raw=raw, rsz=rsz,
                         chars=schars))
    return dict(pe32=False, mach=mach, nsec=nsec, chars=fchars, entry=entry,
                image_base=ib, size_of_image=szimg, size_of_headers=szhdr,
                subsystem=sub, dll_chars=dllch, secs=secs, opt_off=opt,
                file_chars_off=base + 4, sec_table_off=sec, osz=osz)


def find_fatality_region(recs, d):
    for i, r in enumerate(recs):
        chunk = d[r['off']:r['off'] + min(r['span'], 0x200000)]
        if b'fatality.win' in chunk:
            return i
    return None


def rebuild_dll(d, r, pe, new_base=None):
    """Собрать PE-образ региона в байты dll (чистка + опц. ребейс)."""
    blob = bytearray(d[r['off']:r['off'] + r['span']])
    if pe is None:
        sys.exit('регион без PE — сырой формат, не поддержан')

    def rel(off_abs):
        """Абсолютный файловый офсет → офсет внутри blob региона."""
        o = off_abs - r['off']
        if not (0 <= o < len(blob)):
            sys.exit('офсет %#x вне региона' % off_abs)
        return o

    if not pe['pe32']:
        # чистка заголовка
        struct.pack_into('<I', blob, rel(pe['opt_off'] + 64), 0)  # CheckSum
        # FileHeader: DLL | EXECUTABLE | LARGE_ADDRESS_AWARE
        struct.pack_into('<H', blob, rel(pe['file_chars_off'] + 14),
                         (pe['chars'] | 0x2000 | 0x0002 | 0x0020) & ~0x0001)
        # секции: сырой дамп-обёртке — RWX и рабочее имя
        for i, s in enumerate(pe['secs']):
            soff = rel(pe['sec_table_off'] + i * 40)
            if s['name'] == '.dump':
                blob[soff:soff + 8] = b'.text\x00\x00\x00'
                struct.pack_into('<I', blob, soff + 36, 0xE0000020)

        if new_base is not None and new_base != pe['image_base']:
            old = pe['image_base']
            imgsize = pe['size_of_image']
            # скан u64-указателей внутри образа → правка + сбор .reloc
            rel_entries = []
            data_off = pe['size_of_headers']
            # данные секций в файле (обычно raw == va для обёрток)
            for s in pe['secs']:
                start, end = s['raw'], s['raw'] + s['rsz']
                for fo in range(start, min(end, len(blob) - 7), 8):
                    v, = struct.unpack_from('<Q', blob, fo)
                    if old <= v < old + imgsize:
                        struct.pack_into('<Q', blob, fo, v - old + new_base)
                        rva = (fo - s['raw']) + s['va']
                        rel_entries.append((rva, 0xA000))  # DIR64
            if not rel_entries:
                sys.exit('ребейс: внутренних указателей не найдено')
            # блок релоков: собираем в конец файла, подравниваем по 4K
            reloc = bytearray()
            rel_entries.sort()
            i = 0
            while i < len(rel_entries):
                page_rva = rel_entries[i][0] & ~0xFFF
                grp = [e for e in rel_entries[i:]
                       if e[0] & ~0xFFF == page_rva]
                reloc += struct.pack('<II', page_rva, 8 + 2 * len(grp))
                for rva, t in grp:
                    reloc += struct.pack('<H', t | (rva & 0xFFF))
                i += len(grp)
            reloc += struct.pack('<II', 0, 0)  # terminator
            while len(reloc) % 4096:
                reloc += b'\x00'
            reloc_rva = (len(blob) + 0xFFF) & ~0xFFF
            while len(blob) < reloc_rva:
                blob += b'\x00'
            blob += reloc
            # директория релоков (индекс5) + снять RELOCS_STRIPPED
            struct.pack_into('<II', blob, rel(pe['opt_off'] + 112 + 5 * 8),
                             reloc_rva, len(reloc))
            fc, = struct.unpack_from('<H', blob, rel(pe['file_chars_off'] + 14))
            struct.pack_into('<H', blob, rel(pe['file_chars_off'] + 14),
                             fc & ~0x1)
            # ImageBase
            struct.pack_into('<Q', blob, rel(pe['opt_off'] + 24), new_base)
            # SizeOfImage += рело-страниц
            szimg, = struct.unpack_from('<I', blob, rel(pe['opt_off'] + 56))
            struct.pack_into('<I', blob, rel(pe['opt_off'] + 56),
                             szimg + (len(reloc)))
            # расширить последнюю секцию (данные релоков должны в неё попасть)
            last = rel(pe['sec_table_off'] + (pe['nsec'] - 1) * 40)
            vsz, = struct.unpack_from('<I', blob, last + 8)
            sec_va, = struct.unpack_from('<I', blob, last + 12)
            new_vsz = reloc_rva + len(reloc) - sec_va
            if new_vsz > vsz:
                struct.pack_into('<I', blob, last + 8, new_vsz)
    return bytes(blob)


def main():
    ap = argparse.ArgumentParser(description='UNPK .bin → .dll маппер')
    ap.add_argument('dump')
    ap.add_argument('--list', action='store_true', help='показать регионы')
    ap.add_argument('--region', type=int, help='индекс региона (с 0)')
    ap.add_argument('--all', action='store_true', help='извлечь все регионы')
    ap.add_argument('-o', '--out', help='выходной файл .dll')
    ap.add_argument('-d', '--outdir', default='.', help='каталог для --all')
    ap.add_argument('--base', help='новый ImageBase (0x...), включает ребейс')
    args = ap.parse_args()

    u = parse_unpk(args.dump)
    d, recs = u['d'], u['recs']
    print('UNPK v%d: %d регионов, total=%#x' % (u['ver'], u['count'], u['total']))

    for i, r in enumerate(recs):
        pe = pe_info(d, r['off'])
        hint = ''
        chunk = d[r['off']:r['off'] + min(r['span'], 0x200000)]
        if b'fatality.win' in chunk:
            hint = ' <== fatality'
            if pe and not pe.get('pe32'):
                print(' [%d] va=%#x off=%#x span=%#x flags=%d  '
                      'PE32+ entry=%#x base=%#x img=%d nsec=%d%s'
                      % (i, r['va'], r['off'], r['span'], r['flags'],
                         pe['entry'], pe['image_base'], pe['size_of_image'],
                         pe['nsec'], hint))
            else:
                print(' [%d] va=%#x off=%#x span=%#x flags=%d  %s%s'
                      % (i, r['va'], r['off'], r['span'], r['flags'],
                         'PE32' if pe else 'нет PE', hint))
    if args.list:
        return

    new_base = int(args.base, 0) if args.base else None

    if args.all:
        os.makedirs(args.outdir, exist_ok=True)
        todo = range(len(recs))
    elif args.region is not None:
        todo = [args.region]
    else:
        auto = find_fatality_region(recs, d)
        if auto is None:
            sys.exit('регион с fatality не найден — укажите --region')
        print('авто-выбор региона %d (fatality)' % auto)
        todo = [auto]

    for i in todo:
        r = recs[i]
        pe = pe_info(d, r['off'])
        out = args.out
        if out is None or args.all:
            out = os.path.join(args.outdir, 'region%d.dll' % i)
        blob = rebuild_dll(d, r, pe, new_base=new_base)
        with open(out, 'wb') as f:
            f.write(blob)
        print('OK: регион %d → %s (%d байт)' % (i, out, len(blob)))


if __name__ == '__main__':
    main()
