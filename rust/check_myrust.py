#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Сканер папки MyRust: смотрит всю папку и выписывает файлы,
которые нужны для оффсетов (Assembly-CSharp.dll, mono, GameAssembly, exe).

Запуск:
    python check_myrust.py                 -> ищет C:\\MYRUST
    python check_myrust.py D:\\другой\\путь -> сканирует указанный путь

Результат: вывод в консоль + файл myrust_scan.txt рядом со скриптом.
Ничего лишнего не меняет и никуда не отправляет — только читает.
"""

import hashlib
import os
import struct
import sys
import time

TARGET = sys.argv[1] if len(sys.argv) > 1 else r"C:\MYRUST"

try:  # кириллица в консоли Windows не должна ронять вывод
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

LINES = []


def out(s=""):
    print(s)
    LINES.append(s)


def human(n):
    n = float(n)
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if n < 1024.0:
            return "%d B" % n if unit == "B" else "%.1f %s" % (n, unit)
        n /= 1024.0
    return "%.1f PB" % n


def sha256(path):
    h = hashlib.sha256()
    try:
        with open(path, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
        return h.hexdigest()
    except Exception as exc:
        return "<ошибка чтения: %s>" % exc


def pe_info(path):
    """Разрядность PE (x86/x64) — читает заголовок, 4 КБ."""
    try:
        with open(path, "rb") as f:
            head = f.read(4096)
        if len(head) < 0x40 or head[:2] != b"MZ":
            return "не PE"
        e_lfanew = struct.unpack_from("<I", head, 0x3C)[0]
        if e_lfanew + 6 <= len(head):
            sig = head[e_lfanew:e_lfanew + 6]
        else:
            with open(path, "rb") as f:
                f.seek(e_lfanew)
                sig = f.read(6)
        if sig[:4] != b"PE\0\0":
            return "битый PE"
        machine = struct.unpack_from("<H", sig, 4)[0]
        return {0x14C: "x86 (32-bit)", 0x8664: "x64 (64-bit)"}.get(machine, "machine=0x%X" % machine)
    except Exception as exc:
        return "<? %s>" % exc


def mtime_str(path):
    try:
        return time.strftime("%Y-%m-%d %H:%M", time.localtime(os.path.getmtime(path)))
    except Exception:
        return "?"


def is_interesting(path):
    name = os.path.basename(path).lower()
    if name in ("assembly-csharp.dll", "gameassembly.dll", "global-metadata.dat"):
        return True
    if name.startswith("mono") and name.endswith(".dll"):
        return True
    if name.endswith(".exe"):
        return True
    return False


def main():
    out("=" * 62)
    out("MYRUST SCAN")
    out("папка: %s" % TARGET)
    out("=" * 62)

    if not os.path.isdir(TARGET):
        out()
        out("[!] Папка не найдена. Проверь путь.")
        out("    Если клиент стоит не в C:\\MYRUST — запусти:")
        out("      python check_myrust.py <путь_к_папке_клиента>")
        out("    Похожие папки на C:\\:")
        try:
            for entry in sorted(os.listdir("C:\\")):
                full = os.path.join("C:\\", entry)
                if os.path.isdir(full) and ("rust" in entry.lower() or "myrust" in entry.lower()):
                    out("      - %s" % full)
        except Exception:
            pass
        write_out()
        return 1

    # ---------- обход ----------
    dir_stats = {}          # путь -> (кол-во файлов, байт)
    all_files = []          # все файлы
    key_files = []          # exe / Assembly-CSharp / mono / GameAssembly / metadata
    managed_dirs = []       # папки Managed
    data_dirs = []          # папки *_Data (Unity)

    for root, dirs, files in os.walk(TARGET):
        dirs.sort()
        total = 0
        for fn in files:
            fp = os.path.join(root, fn)
            try:
                size = os.path.getsize(fp)
            except OSError:
                size = 0
            total += size
            all_files.append((fp, size))
            low = fn.lower()
            if is_interesting(fp):
                key_files.append((fp, size))
            if low.endswith(".dll") and os.path.basename(root).lower() == "managed":
                managed_dirs.append((fp, size))
        dir_stats[root] = (len(files), total)
        base = os.path.basename(root).lower()
        if base.endswith("_data") and base != "il2cpp_data":
            data_dirs.append(root)

    total_files = len(all_files)
    total_bytes = sum(s for _, s in all_files)

    # рекурсивные (суммарные по поддереву) статистики папок
    sub = {p: [fc, bs] for p, (fc, bs) in dir_stats.items()}
    for path in sorted(dir_stats, key=lambda p: -len(p)):
        parent = os.path.dirname(path.rstrip("\\/"))
        if parent in sub and parent != path:
            sub[parent][0] += sub[path][0]
            sub[parent][1] += sub[path][1]

    # ---------- вердикт ----------
    names = {os.path.basename(p).lower() for p, _ in key_files}
    has_csharp = "assembly-csharp.dll" in names
    has_gameassembly = "gameassembly.dll" in names
    has_metadata = "global-metadata.dat" in names
    mono_files = sorted(p for p, _ in key_files
                        if os.path.basename(p).lower().startswith("mono")
                        and os.path.basename(p).lower().endswith(".dll"))

    out()
    out("[ВЕРДИКТ]")
    if has_csharp and not has_gameassembly:
        out("  RUNTIME = MONO (Assembly-CSharp.dll есть, GameAssembly.dll нет)")
        out("  -> это старый Unity-клиент (эпоха 240 девблога), оффсеты через mono API")
    elif has_gameassembly:
        out("  RUNTIME = IL2CPP (GameAssembly.dll есть)")
        if has_metadata:
            out("  global-metadata.dat найден")
        if not has_csharp:
            out("  Assembly-CSharp.dll нет — для il2cpp это нормально")
    elif has_csharp and has_gameassembly:
        out("  RUNTIME = ??? (есть И Assembly-CSharp.dll, И GameAssembly.dll)")
    else:
        out("  [!] Ни Assembly-CSharp.dll, ни GameAssembly.dll не найдены.")
        out("      Возможно, это не папка клиента Unity-игры — проверь путь.")
    if not mono_files:
        out("  mono*.dll не найден" + (" (нормально для il2cpp)" if has_gameassembly else " (!)"))
    for mp in mono_files:
        out("  mono рантайм: %s" % os.path.relpath(mp, TARGET))
    if data_dirs:
        for dd in data_dirs:
            out("  Unity Data-папка: %s" % os.path.relpath(dd, TARGET))

    out()
    out("[ИТОГО]")
    out("  файлов: %d, папок: %d, общий объём: %s"
        % (total_files, len(dir_stats), human(total_bytes)))

    # ---------- верхний уровень ----------
    out()
    out("[ВЕРХНИЙ УРОВЕНЬ %s]" % TARGET)
    try:
        for entry in sorted(os.listdir(TARGET)):
            full = os.path.join(TARGET, entry)
            if os.path.isdir(full):
                fc, bs = sub.get(full, [0, 0])
                out("  [ПАПКА] %-40s %s, файлов: %d" % (entry, human(bs), fc))
            else:
                sz = os.path.getsize(full)
                out("  [ФАЙЛ ] %-40s %s" % (entry, human(sz)))
    except Exception as exc:
        out("  <ошибка чтения: %s>" % exc)

    # ---------- дерево папок (глубина <= 4) ----------
    out()
    out("[ДЕРЕВО ПАПОК] (глубина <= 4, файлов/байт)")
    target_depth = TARGET.rstrip("\\/").count(os.sep)
    for path in sorted(dir_stats):
        rel = os.path.relpath(path, TARGET)
        if rel == ".":
            continue
        depth = rel.count(os.sep) + 1
        if depth > 4:
            continue
        fc, bs = sub.get(path, [0, 0])
        out("  %s%s/  (%d файлов, %s)"
            % ("    " * (depth - 1), os.path.basename(path), fc, human(bs)))

    # ---------- КЛЮЧЕВЫЕ ФАЙЛЫ ----------
    out()
    out("[КЛЮЧЕВЫЕ ФАЙЛЫ] — именно это мне нужно")
    out("  (путь | размер | PE | изменён | sha256)")
    for fp, sz in sorted(key_files):
        rel = os.path.relpath(fp, TARGET)
        ext = os.path.splitext(fp)[1].lower()
        pe = pe_info(fp) if ext in (".exe", ".dll") else "-"
        out("  %s" % rel)
        out("      %s | %s | %s | %s"
            % (human(sz), pe, mtime_str(fp), sha256(fp)))

    # ---------- Managed ----------
    out()
    if managed_dirs:
        out("[ПАПКА Managed] (все dll — там лежат классы игры)")
        for fp, sz in sorted(managed_dirs):
            out("  %-55s %s" % (os.path.relpath(fp, TARGET), human(sz)))
    else:
        out("[ПАПКА Managed] не найдена")

    # ---------- global-metadata ----------
    out()
    if has_metadata:
        for fp, sz in key_files:
            if os.path.basename(fp).lower() == "global-metadata.dat":
                out("[global-metadata.dat] %s (%s)" % (os.path.relpath(fp, TARGET), human(sz)))
    else:
        out("[global-metadata.dat] не найден (для mono это нормально)")

    # ---------- остальное: сводка по расширениям ----------
    out()
    out("[ОСТАЛЬНОЕ: сводка по расширениям]")
    by_ext = {}
    key_set = {p for p, _ in key_files}
    for fp, sz in all_files:
        if fp in key_set:
            continue
        ext = os.path.splitext(fp)[1].lower() or "<без расширения>"
        cnt, byt = by_ext.get(ext, (0, 0))
        by_ext[ext] = (cnt + 1, byt + sz)
    for ext, (cnt, byt) in sorted(by_ext.items(), key=lambda kv: -kv[1][1])[:25]:
        out("  %-22s %6d файлов  %s" % (ext, cnt, human(byt)))

    # ---------- что скинуть ----------
    out()
    out("[ЧТО СКИНУТЬ МНЕ]")
    out("  1. Этот файл: myrust_scan.txt")
    out("  2. Ключевые файлы из секции [КЛЮЧЕВЫЕ ФАЙЛЫ] (особенно")
    out("     Assembly-CSharp.dll, mono*.dll, exe игры) — архивом zip.")
    out()
    out("Готово. Результат сохранён в myrust_scan.txt")

    write_out()
    return 0


def write_out():
    out_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "myrust_scan.txt")
    try:
        with open(out_path, "w", encoding="utf-8") as f:
            f.write("\n".join(LINES) + "\n")
        print("Файл: %s" % out_path)
    except Exception as exc:
        print("Не удалось записать myrust_scan.txt: %s" % exc)


if __name__ == "__main__":
    sys.exit(main())
