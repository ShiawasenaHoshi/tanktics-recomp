# Рекомпилятор Tanktics, веха 1 (главное меню на macOS): план реализации

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** программа `tanktics` на macOS arm64 исполняет перекомпилированный `tankEngl.exe` и показывает кликабельное главное меню.

**Architecture:** Ghidra headless выгружает raw P-code всех функций в JSON; генератор на Python переводит его в C, который
работает с 32-битным гостевым окном памяти через макросы `MEM*`; рантайм на C грузит образ exe пользователя, связывает
импорты с трамплинами и реализует Win32/COM/DirectDraw/DirectInput поверх SDL2.

**Tech Stack:** Ghidra 12.2 (Java GhidraScript), Python 3.9 (stdlib; pytest и unicorn только для тестов), C11 + clang,
CMake, SDL2 API (через `sdl2-compat` на Mac).

Спецификация: `docs/superpowers/specs/2026-11-29-recompiler-design.md`. Анализ exe: `docs/analysis.md`.

## Global Constraints

- Поддерживается только `tankEngl.exe` с SHA-256 `91420e7722daebd0adeb8d70aead274be577efc666f5c9a6d364848745679f87`.
- Образ кладётся по своим адресам: база `0x400000`, `SizeOfImage` `0x2fa000`, точка входа `0x44ac70`.
- Раскладка гостевой памяти: TEB `0x00010000`, PEB `0x00011000`, стек `0x00100000–0x00200000` (начальный ESP `0x001ffff0`),
  образ `0x00400000–0x006fa000`, куча `0x10000000–0x3fffffff`, объекты хоста `0x40000000–0x4fffffff`,
  трамплины `0xf0000000+` (`GUEST_RETURN` = `0xf0000000`). Первые 64 КБ — `PROT_NONE`.
- Только код `runtime/mem.c`/`runtime/mem.h` делает арифметику `base + a`. Остальные читают и пишут гостевую память
  через `MEM*`/`WMEM*`/`mem_read_block`/`mem_write_block`.
- Хостовые указатели никогда не записываются в память или регистры гостя. Хендлы — индексы или гостевые адреса.
- Структуры гостя хост читает только по полям через `MEM*`, никогда приведением типа.
- Регистры в `struct CPU` — значения в порядке байтов хоста; части регистров — сдвиги и маски, не объединения.
- `FS_OFFSET` = `0x10000`, `GS_OFFSET` = 0.
- Нереализованный импорт — фатальная ошибка `unimplemented: DLL!name`.
- Файлы игры, выгрузка Ghidra и сгенерированный C — вне git: `original/`, `disc/`, `re/`, `build/`.
- Python-код совместим с 3.9 (без `match`, без `X | Y` в аннотациях).
- Сообщения коммитов на английском, в конце строка `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Отклонение от спецификации, принятое в плане

Спецификация предлагала распознавать `FIST`/`FISTP` по мнемонике. План делает проще и шире: **любая операция
`FLOAT_ROUND` переводится в `x87_round(c, x)`**, которая округляет по полю RC из `FPUControlWord`. SLEIGH выражает через
`round()` и `FIST`/`FISTP`, и `FRNDINT` — на настоящем x86 все три учитывают RC. Результат тот же, особого случая нет.
В задаче 6 этот пункт спецификации обновляется.

## Структура файлов

```
CMakeLists.txt                 сборка: runtime, win32, dx, audio, platform, src, gen, тесты
tools/__init__.py
tools/prepare_game.sh          образ .mdf → original/cd (ISO) и original/game (из data1.cab)
tools/mdf2iso.py               дорожка данных Mode 2 → ISO
tools/export.sh                Ghidra headless → re/pcode/
tools/ghidra/ExportPcode.java  создание функций по указателям в код + выгрузка P-code
tools/recomp/__init__.py
tools/recomp/__main__.py       CLI: regs | gen | snippet
tools/recomp/model.py          загрузка re/pcode/*
tools/recomp/regs.py           таблица регистров SLEIGH → поля struct CPU и выражения доступа
tools/recomp/ops.py            P-code op → C
tools/recomp/emit.py           функции, модули, dispatch-таблица, отчёт
runtime/cpu_regs.h             СГЕНЕРИРОВАНО из языка x86 Ghidra (не из игры), в git
runtime/cpu_regs.c             СГЕНЕРИРОВАНО: cpu_get/cpu_set по имени (для тестов), в git
runtime/mem.h, mem.c           окно памяти, MEM*/WMEM*, блочное копирование, guest-аллокатор объектов хоста
runtime/x87.h, x87.c           f80 <-> double, x87_round по RC, trunc с «неопределённым целым»
runtime/userops.h, userops.c   CALLOTHER: LOCK, UNLOCK, segment, cpuid, rdtsc
runtime/recomp.h               всё, что включает сгенерированный C
runtime/dispatch.h, dispatch.c таблица «гость → хост», трамплины, guest_call
runtime/diag.h, diag.c         fatal, теневой стек, SIGSEGV, трассировка
runtime/loader.h, loader.c     PE: секции, IAT → трамплины, TEB/PEB, стек
runtime/heap.h, heap.c         кучи гостя (HeapAlloc/VirtualAlloc/GlobalAlloc)
runtime/handles.h, handles.c   таблица хендлов
win32/imports.h, imports.c     ImportDef, поиск импорта по DLL!имени
win32/kernel32.c               CRT-старт, память, TLS, строки, время, модули
win32/files.c                  файлы, пути, CD
win32/user32.c                 окно, очередь сообщений, курсор, ресурсы строк
win32/misc.c                   gdi32, advapi32, winmm (таймеры), ole32
dx/com.h, com.c                гостевые COM-объекты, таблицы методов
dx/ddraw.c                     IDirectDraw/2, поверхности, палитра, клиппер, перечисление
dx/dinput.c                    IDirectInputA, устройства
dx/dmusic.c                    объект DirectMusic с IUnknown
audio/mss32.c                  заглушки Miles
platform/platform.h            интерфейс платформы
platform/sdl.c                 SDL2: окно, вывод кадра, события, скрипт, снимок
src/main.c                     разбор аргументов, запуск
tests/py/                      pytest: выгрузка, генератор, Unicorn
tests/c/                       тесты рантайма (ctest)
build/gen/                     сгенерированный C (вне git)
```

---

### Task 1: Каркас проекта и подготовка данных игры

**Files:**
- Create: `CMakeLists.txt`, `tools/__init__.py`, `tools/mdf2iso.py`, `tools/prepare_game.sh`, `tests/py/conftest.py`,
  `tests/py/test_prepare.py`, `README.md`
- Modify: `.gitignore`

**Interfaces:**
- Produces: `original/cd/` (содержимое диска, включая `TANKTICS.ICO`), `original/game/` (`tankEngl.exe`, `data/tankdata.bin`);
  фикстура pytest `game_dir`/`cd_dir` (пропуск, если папок нет); виртуальное окружение `.venv` с pytest и unicorn.

- [ ] **Step 1: Установить инструменты и окружение**

```bash
brew install cmake
cd <repo root>
python3 -m venv .venv
.venv/bin/pip install -q pytest unicorn==2.1.1
.venv/bin/python -c "import unicorn, pytest; print(unicorn.__version__)"
```
Expected: `2.1.1`.

- [ ] **Step 2: Дописать .gitignore**

Добавить в конец `.gitignore`:
```
.venv/
__pycache__/
*.pyc
```

- [ ] **Step 3: Написать падающий тест подготовки данных**

`tests/py/conftest.py`:
```python
import os
import sys

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, ROOT)


def _dir_or_skip(path, marker):
    if not os.path.exists(os.path.join(path, marker)):
        pytest.skip("нет данных игры: %s" % path)
    return path


@pytest.fixture
def game_dir():
    return _dir_or_skip(os.environ.get("TANKTICS_GAME_DIR", os.path.join(ROOT, "original", "game")), "tankEngl.exe")


@pytest.fixture
def cd_dir():
    return _dir_or_skip(os.environ.get("TANKTICS_CD_DIR", os.path.join(ROOT, "original", "cd")), "TANKTICS.ICO")


@pytest.fixture
def pcode_dir():
    return _dir_or_skip(os.path.join(ROOT, "re", "pcode"), "functions.json")
```

`tests/py/test_prepare.py`:
```python
import hashlib
import os

EXE_SHA = "91420e7722daebd0adeb8d70aead274be577efc666f5c9a6d364848745679f87"


def test_game_exe_hash(game_dir):
    data = open(os.path.join(game_dir, "tankEngl.exe"), "rb").read()
    assert hashlib.sha256(data).hexdigest() == EXE_SHA


def test_tankdata_present(game_dir):
    path = os.path.join(game_dir, "data", "tankdata.bin")
    assert os.path.getsize(path) == 26587019
    assert open(path, "rb").read(4) == b"KALI"


def test_cd_has_icon_and_install(cd_dir):
    assert os.path.isfile(os.path.join(cd_dir, "TANKTICS.ICO"))
    assert os.path.isfile(os.path.join(cd_dir, "install", "data1.cab"))
```

- [ ] **Step 4: Запустить тест**

Run: `rm -rf original/cd && .venv/bin/pytest tests/py/test_prepare.py -v`
Expected: `test_cd_has_icon_and_install` SKIPPED (папки `original/cd` нет). Это ожидаемо до шага 6.

- [ ] **Step 5: Написать конвертер и скрипт подготовки**

`tools/mdf2iso.py`:
```python
"""Извлекает дорожку данных (Mode 1 или Mode 2 Form 1, 2352 байта на сектор) из образа .mdf в ISO."""
import sys

SYNC = bytes([0x00] + [0xFF] * 10 + [0x00])


def convert(src, dst):
    n = 0
    with open(src, "rb") as f, open(dst, "wb") as o:
        while True:
            sec = f.read(2352)
            if len(sec) < 2352 or sec[:12] != SYNC:
                break
            mode = sec[15]
            if mode == 1:
                o.write(sec[16:2064])
            elif mode == 2:
                o.write(sec[24:2072])
            else:
                break
            n += 1
    return n


if __name__ == "__main__":
    count = convert(sys.argv[1], sys.argv[2])
    print("%d data sectors" % count)
```

`tools/prepare_game.sh`:
```bash
#!/bin/sh
# Использование: tools/prepare_game.sh disc/TANKTICS.mdf
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
MDF=$1
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
python3 -I "$ROOT/tools/mdf2iso.py" "$MDF" "$TMP/disc.iso"
rm -rf "$ROOT/original/cd" && mkdir -p "$ROOT/original/cd"
(cd "$ROOT/original/cd" && bsdtar -xf "$TMP/disc.iso")
chmod -R u+rw "$ROOT/original/cd"
mkdir -p "$TMP/cab"
unshield -d "$TMP/cab" x "$ROOT/original/cd/install/data1.cab" >/dev/null
rm -rf "$ROOT/original/game" && mkdir -p "$ROOT/original/game"
cp -R "$TMP/cab/Program_Executable_Files/." "$ROOT/original/game/"
echo "ok: original/cd and original/game"
```

Run: `chmod +x tools/prepare_game.sh && tools/prepare_game.sh disc/TANKTICS.mdf`
Expected: `132435 data sectors`, затем `ok: original/cd and original/game`.

- [ ] **Step 6: Каркас CMake и README**

`CMakeLists.txt` (пока только каркас; цели добавляются в следующих задачах):
```cmake
cmake_minimum_required(VERSION 3.20)
project(tanktics C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()
add_compile_options(-Wall -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable)
enable_testing()
set(GEN_DIR ${CMAKE_SOURCE_DIR}/build/gen)
```

`tools/__init__.py`: пустой файл.

`README.md`:
````markdown
# Tanktics port

Порт Tanktics (DMA Design, 1999) с Windows на macOS/Android/Wii через статическую рекомпиляцию.
Файлы игры в репозиторий не входят: нужен собственный образ диска.

## Подготовка

```bash
tools/prepare_game.sh disc/TANKTICS.mdf   # original/cd и original/game
tools/export.sh                           # Ghidra → re/pcode
python3 -m tools.recomp gen re/pcode build/gen
cmake -S . -B build/cmake && cmake --build build/cmake -j
build/cmake/tanktics --game original/game --cd original/cd
```

Дизайн: `docs/superpowers/specs/2026-11-29-recompiler-design.md`.
````

- [ ] **Step 7: Тесты проходят**

Run: `.venv/bin/pytest tests/py/test_prepare.py -v && cmake -S . -B build/cmake >/dev/null && echo cmake-ok`
Expected: 3 passed, `cmake-ok`.

- [ ] **Step 8: Commit**

```bash
git add .gitignore CMakeLists.txt README.md tools/__init__.py tools/mdf2iso.py tools/prepare_game.sh tests/py/conftest.py tests/py/test_prepare.py
git commit -m "Add project skeleton and game data preparation"
```

---

### Task 2: Выгрузка P-code из Ghidra

**Files:**
- Create: `tools/ghidra/ExportPcode.java`, `tools/export.sh`, `tests/py/test_export.py`

**Interfaces:**
- Consumes: `original/game/tankEngl.exe`, необязательный `re/missing_entries.txt` (по одному hex-адресу на строку).
- Produces в `re/pcode/`:
  - `functions.json`: `[{"entry": int, "name": str, "block": str, "ranges": [[start, end_exclusive], ...]}]`, отсортировано по `entry`;
  - `insns.jsonl`: по строке на инструкцию `{"a": int, "n": int, "m": str, "f": int, "ops": [[opname, out, [in...]], ...], "flows": [int...] }`,
    где varnode — `[space, offset, size]`, `space` из `ram|register|unique|const`, `out` — varnode или `null`,
    `flows` только у инструкций с `BRANCHIND` (цели, найденные Ghidra), `f` — вход функции, `n` — длина;
  - `registers.json`: `[{"name": str, "offset": int, "size": int, "base": str}]` для всех регистров языка;
  - `userops.json`: `["segment", "LOCK", ...]` — индекс = номер userop;
  - `created.json`: `{"created": [int...], "failed": [int...]}` — функции, созданные по указателям в код.

- [ ] **Step 1: Написать падающий тест выгрузки**

`tests/py/test_export.py`:
```python
import json
import os


def load(pcode_dir, name):
    return json.load(open(os.path.join(pcode_dir, name)))


def test_functions_include_code_pointer_targets(pcode_dir):
    entries = {f["entry"] for f in load(pcode_dir, "functions.json")}
    assert 0x44ac70 in entries          # точка входа CRT
    assert 0x45a030 in entries          # WndProc, только через immediate
    assert 0x45c270 in entries          # колбэк EnumDisplayModes
    assert len(entries) > 2900


def test_registers_layout(pcode_dir):
    regs = {r["name"]: r for r in load(pcode_dir, "registers.json")}
    assert regs["FS_OFFSET"]["offset"] == 0x110 and regs["FS_OFFSET"]["size"] == 4
    assert regs["AH"]["offset"] == 1 and regs["AH"]["base"] == "EAX"
    assert regs["ST0"]["offset"] == 0x1100 and regs["ST0"]["size"] == 10


def test_insn_records_have_pcode(pcode_dir):
    with open(os.path.join(pcode_dir, "insns.jsonl")) as f:
        first = json.loads(f.readline())
    assert set(first) >= {"a", "n", "m", "f", "ops"}
    assert all(len(op) == 3 for op in first["ops"])


def test_userops_named(pcode_dir):
    names = load(pcode_dir, "userops.json")
    assert "LOCK" in names and "segment" in names
```

Run: `.venv/bin/pytest tests/py/test_export.py -v`
Expected: все SKIPPED (нет `re/pcode/functions.json`).

- [ ] **Step 2: Написать GhidraScript**

`tools/ghidra/ExportPcode.java`:
```java
// Выгрузка raw P-code для рекомпилятора Tanktics.
// Аргумент скрипта: абсолютный путь выходной папки; необязательный второй — файл missing_entries.txt.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.lang.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.pcode.*;
import ghidra.program.model.scalar.Scalar;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class ExportPcode extends GhidraScript {
    private boolean isCodeStart(Address a) {
        MemoryBlock b = currentProgram.getMemory().getBlock(a);
        return b != null && b.isExecute() && getInstructionAt(a) != null;
    }

    private void tryCreate(long off, Set<Long> created, Set<Long> failed) throws Exception {
        Address a = toAddr(off);
        MemoryBlock b = currentProgram.getMemory().getBlock(a);
        if (b == null || !b.isExecute()) return;
        if (getFunctionAt(a) != null) return;
        if (getInstructionAt(a) == null) disassemble(a);
        if (getInstructionAt(a) == null) { failed.add(off); return; }
        Function f = createFunction(a, null);
        if (f == null) failed.add(off); else created.add(off);
    }

    private String vn(Varnode v) {
        if (v == null) return "null";
        String sp = v.getAddress().getAddressSpace().getName();
        if (v.isConstant()) sp = "const";
        else if (v.isRegister()) sp = "register";
        else if (v.isUnique()) sp = "unique";
        else if (v.getAddress().isMemoryAddress()) sp = "ram";
        return "[\"" + sp + "\"," + Long.toUnsignedString(v.getOffset()) + "," + v.getSize() + "]";
    }

    private static String esc(String s) {
        return s.replace("\\", "\\\\").replace("\"", "\\\"");
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        Path out = Paths.get(args[0]);
        Files.createDirectories(out);
        Set<Long> created = new TreeSet<>(), failed = new TreeSet<>();

        // 1. Указатели в код из непосредственных операндов инструкций.
        for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
            for (int i = 0; i < ins.getNumOperands(); i++) {
                for (Object o : ins.getOpObjects(i)) {
                    if (o instanceof Scalar) {
                        long v = ((Scalar) o).getUnsignedValue();
                        if (v >= 0x401000L && v < 0x4c0000L && isCodeStart(toAddr(v))) tryCreate(v, created, failed);
                    }
                }
            }
        }
        // 2. Указатели в код из инициализированных неисполняемых секций.
        for (MemoryBlock b : currentProgram.getMemory().getBlocks()) {
            if (b.isExecute() || !b.isInitialized()) continue;
            for (Address a = b.getStart(); a.compareTo(b.getEnd().subtract(3)) <= 0; a = a.add(4)) {
                long v = Integer.toUnsignedLong(currentProgram.getMemory().getInt(a));
                if (v >= 0x401000L && v < 0x4c0000L && isCodeStart(toAddr(v))) tryCreate(v, created, failed);
            }
        }
        // 3. Адреса из missing_entries.txt.
        if (args.length > 1 && Files.exists(Paths.get(args[1]))) {
            for (String line : Files.readAllLines(Paths.get(args[1]))) {
                line = line.trim();
                if (!line.isEmpty()) tryCreate(Long.parseLong(line.replace("0x", ""), 16), created, failed);
            }
        }
        analyzeChanges(currentProgram);

        // registers.json
        try (PrintWriter w = new PrintWriter(out.resolve("registers.json").toFile(), "UTF-8")) {
            w.print("[");
            boolean first = true;
            for (Register r : currentProgram.getLanguage().getRegisters()) {
                if (!r.getAddress().isRegisterAddress() || r.isProcessorContext()) continue;
                w.print((first ? "" : ",") + "{\"name\":\"" + esc(r.getName()) + "\",\"offset\":" + r.getOffset()
                        + ",\"size\":" + r.getMinimumByteSize() + ",\"base\":\"" + esc(r.getBaseRegister().getName()) + "\"}");
                first = false;
            }
            w.println("]");
        }
        // userops.json
        Language lang = currentProgram.getLanguage();
        try (PrintWriter w = new PrintWriter(out.resolve("userops.json").toFile(), "UTF-8")) {
            w.print("[");
            for (int i = 0; i < lang.getNumberOfUserDefinedOpNames(); i++)
                w.print((i == 0 ? "" : ",") + "\"" + esc(lang.getUserDefinedOpName(i)) + "\"");
            w.println("]");
        }
        // functions.json + insns.jsonl
        try (PrintWriter fw = new PrintWriter(out.resolve("functions.json").toFile(), "UTF-8");
             PrintWriter iw = new PrintWriter(new BufferedWriter(new FileWriter(out.resolve("insns.jsonl").toFile())))) {
            fw.print("[");
            boolean first = true;
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                if (f.isExternal() || f.isThunk() && f.getBody().getNumAddresses() == 0) continue;
                long entry = f.getEntryPoint().getOffset();
                MemoryBlock blk = currentProgram.getMemory().getBlock(f.getEntryPoint());
                StringBuilder rs = new StringBuilder();
                for (AddressRange r : f.getBody()) {
                    if (rs.length() > 0) rs.append(",");
                    rs.append("[").append(r.getMinAddress().getOffset()).append(",").append(r.getMaxAddress().getOffset() + 1).append("]");
                }
                fw.print((first ? "" : ",") + "{\"entry\":" + entry + ",\"name\":\"" + esc(f.getName()) + "\",\"block\":\""
                        + esc(blk == null ? "?" : blk.getName()) + "\",\"ranges\":[" + rs + "]}");
                first = false;
                for (Instruction ins : currentProgram.getListing().getInstructions(f.getBody(), true)) {
                    StringBuilder sb = new StringBuilder();
                    sb.append("{\"a\":").append(ins.getAddress().getOffset()).append(",\"n\":").append(ins.getLength())
                      .append(",\"m\":\"").append(esc(ins.getMnemonicString())).append("\",\"f\":").append(entry).append(",\"ops\":[");
                    PcodeOp[] ops = ins.getPcode();
                    boolean hasBranchInd = false;
                    for (int k = 0; k < ops.length; k++) {
                        PcodeOp op = ops[k];
                        if (op.getOpcode() == PcodeOp.BRANCHIND) hasBranchInd = true;
                        sb.append(k == 0 ? "" : ",").append("[\"").append(op.getMnemonic()).append("\",").append(vn(op.getOutput())).append(",[");
                        for (int j = 0; j < op.getNumInputs(); j++) sb.append(j == 0 ? "" : ",").append(vn(op.getInput(j)));
                        sb.append("]]");
                    }
                    sb.append("]");
                    if (hasBranchInd) {
                        sb.append(",\"flows\":[");
                        Address[] fl = ins.getFlows();
                        for (int k = 0; k < fl.length; k++) sb.append(k == 0 ? "" : ",").append(fl[k].getOffset());
                        sb.append("]");
                    }
                    sb.append("}");
                    iw.println(sb);
                }
            }
            fw.println("]");
        }
        try (PrintWriter w = new PrintWriter(out.resolve("created.json").toFile(), "UTF-8")) {
            w.println("{\"created\":" + created + ",\"failed\":" + failed + "}");
        }
        println("ExportPcode: created " + created.size() + " functions, failed " + failed.size());
    }
}
```

- [ ] **Step 3: Написать скрипт запуска**

`tools/export.sh`:
```bash
#!/bin/sh
# Ghidra headless → re/pcode/. Требует GHIDRA_INSTALL_DIR и JAVA_HOME (или значения по умолчанию ниже).
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
GHIDRA=${GHIDRA_INSTALL_DIR:-$HOME/Tools/ghidra_12.2_PUBLIC}
export JAVA_HOME=${JAVA_HOME:-/opt/homebrew/opt/openjdk/libexec/openjdk.jdk/Contents/Home}
PROJ=$(mktemp -d)
trap 'rm -rf "$PROJ"' EXIT
mkdir -p "$ROOT/re"
"$GHIDRA/support/analyzeHeadless" "$PROJ" tt \
  -import "$ROOT/original/game/tankEngl.exe" \
  -scriptPath "$ROOT/tools/ghidra" \
  -postScript ExportPcode.java "$ROOT/re/pcode" "$ROOT/re/missing_entries.txt" \
  -deleteProject 2>&1 | grep -E 'ExportPcode|ERROR|Exception' || true
test -s "$ROOT/re/pcode/functions.json"
echo "ok: re/pcode"
```

Run: `chmod +x tools/export.sh && time tools/export.sh`
Expected: строка `ExportPcode: created N functions, failed M` и `ok: re/pcode` (2–5 минут).

- [ ] **Step 4: Тесты проходят**

Run: `.venv/bin/pytest tests/py/test_export.py -v`
Expected: 4 passed. Если `0x45a030` или `0x45c270` не в списке — посмотреть `re/pcode/created.json` (`failed`):
адрес, внутри тела другой функции, `createFunction` не создаёт. Такой случай записать в `docs/bringup-log.md`
и решить в задаче 14 (подмена или поддержка второй точки входа).

- [ ] **Step 5: Commit**

```bash
git add tools/ghidra/ExportPcode.java tools/export.sh tests/py/test_export.py
git commit -m "Add Ghidra P-code export"
```

---

### Task 3: Таблица регистров и struct CPU

**Files:**
- Create: `tools/recomp/__init__.py`, `tools/recomp/__main__.py`, `tools/recomp/model.py`, `tools/recomp/regs.py`,
  `tests/py/test_regs.py`
- Create (генерируется и коммитится): `runtime/cpu_regs.h`, `runtime/cpu_regs.c`

**Interfaces:**
- Consumes: `re/pcode/registers.json`.
- Produces:
  - `regs.RegFile(registers: list)`; `RegFile.read(offset:int, size:int) -> str` (C-выражение, тип по размеру);
    `RegFile.write(offset:int, size:int, expr:str) -> str` (C-оператор с `;`); `RegFile.bases -> list[(name, offset, size, ctype)]`;
    исключение `regs.RegError`.
  - Поля `struct CPU` называются как базовые регистры SLEIGH с заменой не-алфавитно-цифровых символов на `_`:
    `c->EAX`, `c->CF`, `c->FS_OFFSET`, `c->ST0` (double), `c->FPUControlWord` (uint16_t).
  - C-типы по размеру: 1 → `uint8_t`, 2 → `uint16_t`, 4 → `uint32_t`, 8 → `uint64_t`, 10 → `double`, прочее → `uint8_t NAME[size]`.
  - `runtime/cpu_regs.h`: `typedef struct CPU { ... } CPU;`
  - `runtime/cpu_regs.c`: `int cpu_set(CPU *c, const char *name, uint64_t v); int cpu_get(CPU *c, const char *name, uint64_t *v);
    int cpu_set_f(CPU *c, const char *name, double v); int cpu_get_f(CPU *c, const char *name, double *v);` (0 = успех, -1 = нет имени).
  - CLI: `python3 -m tools.recomp regs re/pcode runtime`.

- [ ] **Step 1: Написать падающий тест**

`tests/py/test_regs.py`:
```python
import pytest
from tools.recomp.regs import RegFile, RegError

REGS = [
    {"name": "EAX", "offset": 0, "size": 4, "base": "EAX"},
    {"name": "AX", "offset": 0, "size": 2, "base": "EAX"},
    {"name": "AL", "offset": 0, "size": 1, "base": "EAX"},
    {"name": "AH", "offset": 1, "size": 1, "base": "EAX"},
    {"name": "CF", "offset": 0x200, "size": 1, "base": "CF"},
    {"name": "eflags", "offset": 0x280, "size": 4, "base": "eflags"},
    {"name": "EIP", "offset": 0x284, "size": 4, "base": "EIP"},
    {"name": "ST0", "offset": 0x1100, "size": 10, "base": "ST0"},
    {"name": "MM0", "offset": 0x1100, "size": 8, "base": "ST0"},
]


def rf():
    return RegFile(REGS)


def test_full_register_read_write():
    assert rf().read(0, 4) == "c->EAX"
    assert rf().write(0, 4, "x") == "c->EAX = (uint32_t)(x);"


def test_subregister_ah_uses_shift_and_mask():
    assert rf().read(1, 1) == "((uint8_t)(c->EAX >> 8))"
    assert rf().write(1, 1, "v") == "c->EAX = (c->EAX & ~(uint32_t)0xff00u) | ((uint32_t)(uint8_t)(v) << 8);"


def test_low_word():
    assert rf().read(0, 2) == "((uint16_t)(c->EAX >> 0))"


def test_float_register_is_double():
    assert rf().read(0x1100, 10) == "c->ST0"
    with pytest.raises(RegError):
        rf().read(0x1100, 8)   # MMX поверх ST0 не поддерживается


def test_bases_exclude_subregisters():
    names = [b[0] for b in rf().bases]
    assert names == ["EAX", "CF", "eflags", "EIP", "ST0"]


def test_unknown_offset_raises():
    with pytest.raises(RegError):
        rf().read(0x5000, 4)
```

Run: `.venv/bin/pytest tests/py/test_regs.py -v`
Expected: FAIL, `ModuleNotFoundError: tools.recomp`.

- [ ] **Step 2: Реализовать model.py и regs.py**

`tools/recomp/__init__.py`: пустой файл.

`tools/recomp/model.py`:
```python
import json
import os


class Model:
    """Выгрузка Ghidra: функции, инструкции, регистры, userops."""

    def __init__(self, pcode_dir):
        self.dir = pcode_dir
        self.functions = json.load(open(os.path.join(pcode_dir, "functions.json")))
        self.registers = json.load(open(os.path.join(pcode_dir, "registers.json")))
        self.userops = json.load(open(os.path.join(pcode_dir, "userops.json")))
        self.entries = {f["entry"] for f in self.functions}
        self._insns = None

    def insns_by_function(self):
        """dict entry -> list of insn dicts, отсортировано по адресу."""
        if self._insns is None:
            res = {}
            with open(os.path.join(self.dir, "insns.jsonl")) as f:
                for line in f:
                    ins = json.loads(line)
                    res.setdefault(ins["f"], []).append(ins)
            for v in res.values():
                v.sort(key=lambda i: i["a"])
            self._insns = res
        return self._insns
```

`tools/recomp/regs.py`:
```python
import re


class RegError(Exception):
    pass


CTYPE = {1: "uint8_t", 2: "uint16_t", 4: "uint32_t", 8: "uint64_t", 10: "double"}


def cname(name):
    return re.sub(r"[^A-Za-z0-9_]", "_", name)


class RegFile:
    def __init__(self, registers):
        bases = {}
        for r in registers:
            if r["name"] == r["base"]:
                bases[r["name"]] = (r["offset"], r["size"])
        # Базовые регистры в порядке смещения; при совпадении смещения — больший первым.
        self.bases = sorted(
            [(cname(n), off, sz, CTYPE.get(sz, "bytes")) for n, (off, sz) in bases.items()],
            key=lambda b: (b[1], -b[2]),
        )

    def _find(self, offset, size):
        for name, off, sz, ctype in self.bases:
            if off <= offset and offset + size <= off + sz:
                return name, off, sz, ctype
        raise RegError("нет регистра для offset=0x%x size=%d" % (offset, size))

    def read(self, offset, size):
        name, off, sz, ctype = self._find(offset, size)
        if ctype == "double":
            if offset == off and size == 10:
                return "c->%s" % name
            raise RegError("доступ к части x87-регистра %s: offset=0x%x size=%d" % (name, offset, size))
        if ctype == "bytes":
            raise RegError("доступ к регистру-массиву %s не поддерживается" % name)
        if offset == off and size == sz:
            return "c->%s" % name
        shift = (offset - off) * 8
        return "((%s)(c->%s >> %d))" % (CTYPE[size], name, shift)

    def write(self, offset, size, expr):
        name, off, sz, ctype = self._find(offset, size)
        if ctype == "double":
            if offset == off and size == 10:
                return "c->%s = (double)(%s);" % (name, expr)
            raise RegError("запись в часть x87-регистра %s" % name)
        if ctype == "bytes":
            raise RegError("запись в регистр-массив %s не поддерживается" % name)
        if offset == off and size == sz:
            return "c->%s = (%s)(%s);" % (name, ctype, expr)
        shift = (offset - off) * 8
        mask = ((1 << (size * 8)) - 1) << shift
        return "c->%s = (c->%s & ~(%s)0x%xu) | ((%s)(%s)(%s) << %d);" % (
            name, name, ctype, mask, ctype, CTYPE[size], expr, shift)

    def struct_header(self):
        lines = ["/* СГЕНЕРИРОВАНО python3 -m tools.recomp regs — из языка x86:LE:32 Ghidra, не из игры. */",
                 "#pragma once", "#include <stdint.h>", "", "typedef struct CPU {"]
        for name, off, sz, ctype in self.bases:
            if ctype == "bytes":
                lines.append("    uint8_t %s[%d]; /* 0x%x */" % (name, sz, off))
            else:
                lines.append("    %s %s; /* 0x%x */" % (ctype, name, off))
        lines += ["} CPU;", "",
                  "int cpu_set(CPU *c, const char *name, uint64_t v);",
                  "int cpu_get(CPU *c, const char *name, uint64_t *v);",
                  "int cpu_set_f(CPU *c, const char *name, double v);",
                  "int cpu_get_f(CPU *c, const char *name, double *v);", ""]
        return "\n".join(lines)

    def accessors_source(self):
        out = ["/* СГЕНЕРИРОВАНО python3 -m tools.recomp regs. */", "#include <string.h>", '#include "cpu_regs.h"', ""]
        for fn, is_f in (("cpu_set", False), ("cpu_get", False), ("cpu_set_f", True), ("cpu_get_f", True)):
            setter = fn.startswith("cpu_set")
            vt = "double" if is_f else "uint64_t"
            sig = "int %s(CPU *c, const char *name, %s %sv)" % (fn, vt, "" if setter else "*")
            out.append(sig + " {")
            for name, off, sz, ctype in self.bases:
                if ctype == "bytes" or (ctype == "double") != is_f:
                    continue
                if setter:
                    out.append('    if (!strcmp(name, "%s")) { c->%s = (%s)v; return 0; }' % (name, name, ctype))
                else:
                    out.append('    if (!strcmp(name, "%s")) { *v = (%s)c->%s; return 0; }' % (name, vt, name))
            out += ["    return -1;", "}", ""]
        return "\n".join(out)
```

`tools/recomp/__main__.py`:
```python
import os
import sys

from .model import Model
from .regs import RegFile


def cmd_regs(pcode_dir, out_dir):
    rf = RegFile(Model(pcode_dir).registers)
    open(os.path.join(out_dir, "cpu_regs.h"), "w").write(rf.struct_header())
    open(os.path.join(out_dir, "cpu_regs.c"), "w").write(rf.accessors_source())
    print("regs: %d base registers" % len(rf.bases))


def main(argv):
    if len(argv) >= 3 and argv[0] == "regs":
        cmd_regs(argv[1], argv[2])
    elif len(argv) >= 3 and argv[0] == "gen":
        from .emit import generate
        generate(argv[1], argv[2], argv[3:])
    elif len(argv) >= 4 and argv[0] == "snippet":
        from .emit import generate_snippets
        generate_snippets(argv[1], argv[2], argv[3])
    else:
        print("usage: python3 -m tools.recomp regs PCODE OUT | gen PCODE OUT [--overrides FILE] | snippet PCODE LIST OUT")
        return 2
    return 0


sys.exit(main(sys.argv[1:]))
```

- [ ] **Step 3: Тесты проходят и регистры генерируются**

Run:
```bash
.venv/bin/pytest tests/py/test_regs.py -v
python3 -m tools.recomp regs re/pcode runtime
grep -E ' (EAX|AH|FS_OFFSET|ST0|FPUControlWord|CF);' runtime/cpu_regs.h
clang -std=c11 -fsyntax-only runtime/cpu_regs.c
```
Expected: 6 passed; `regs: N base registers`; в заголовке есть `uint32_t EAX`, `uint32_t FS_OFFSET`, `double ST0`,
`uint16_t FPUControlWord`, `uint8_t CF`, а `AH` отсутствует (это не базовый регистр); clang без ошибок.

- [ ] **Step 4: Commit**

```bash
git add tools/recomp/__init__.py tools/recomp/__main__.py tools/recomp/model.py tools/recomp/regs.py tests/py/test_regs.py runtime/cpu_regs.h runtime/cpu_regs.c
git commit -m "Add SLEIGH register file mapping and generated CPU struct"
```

---

### Task 4: Перевод P-code операций в C

**Files:**
- Create: `tools/recomp/ops.py`, `tests/py/test_ops.py`

**Interfaces:**
- Consumes: `regs.RegFile`.
- Produces: `ops.OpTranslator(regfile, userops, ctx)`, где `ctx` — объект с методами
  `label(addr:int, idx:int|None) -> str`, `branch(target:int) -> str` (C-код безусловного перехода на ram-адрес),
  `call(target:int) -> str`, `uses_unique(off:int, size:int)` (регистрация локальной переменной), `insn` (текущая инструкция dict).
  `OpTranslator.translate(op:list, idx:int) -> list[str]` — строки C. Исключение `ops.GenError`.
  Список поддерживаемых userops: `ops.KNOWN_USEROPS = {"LOCK", "UNLOCK", "segment", "cpuid", "rdtsc"}`.
- Представление значений: varnode размера 1/2/4/8 — целые биты в `uintN_t`; размера 10 — `double` (понижение float10).
  `FLOAT_*` над размером 4/8 переинтерпретирует биты через `f32b()/b32f()/f64b()/b64f()` из `runtime/x87.h`.
- Unique-varnode → локальная переменная `u<hexoff>_<size>`.

- [ ] **Step 1: Написать падающие тесты**

`tests/py/test_ops.py`:
```python
import pytest
from tools.recomp.regs import RegFile
from tools.recomp.ops import OpTranslator, GenError

REGS = [
    {"name": "EAX", "offset": 0, "size": 4, "base": "EAX"},
    {"name": "ECX", "offset": 4, "size": 4, "base": "ECX"},
    {"name": "ESP", "offset": 0x10, "size": 4, "base": "ESP"},
    {"name": "CF", "offset": 0x200, "size": 1, "base": "CF"},
    {"name": "EIP", "offset": 0x284, "size": 4, "base": "EIP"},
    {"name": "ST0", "offset": 0x1100, "size": 10, "base": "ST0"},
]


class Ctx:
    def __init__(self):
        self.uniques = set()
        self.insn = {"a": 0x401000, "n": 2, "m": "TEST"}

    def label(self, addr, idx=None):
        return "L_%08x" % addr if idx is None else "L_%08x_%d" % (addr, idx)

    def branch(self, target):
        return "goto L_%08x;" % target

    def call(self, target):
        return "f_%08x(c);" % target

    def uses_unique(self, off, size):
        self.uniques.add((off, size))


def tr(op, idx=0):
    return OpTranslator(RegFile(REGS), ["segment", "LOCK"], Ctx()).translate(op, idx)


R_EAX = ["register", 0, 4]
R_ECX = ["register", 4, 4]
R_CF = ["register", 0x200, 1]
U8 = ["unique", 0x100, 4]
C5 = ["const", 5, 4]


def test_int_add_to_register():
    assert tr(["INT_ADD", R_EAX, [R_EAX, C5]]) == ["c->EAX = (uint32_t)((uint32_t)((uint32_t)c->EAX + (uint32_t)(uint32_t)0x5u));"]


def test_int_carry():
    out = tr(["INT_CARRY", R_CF, [R_EAX, R_ECX]])
    assert out == ["c->CF = (uint8_t)((uint8_t)((uint32_t)((uint32_t)c->EAX + (uint32_t)c->ECX) < (uint32_t)c->EAX));"]


def test_load_store_use_mem_macros():
    assert tr(["LOAD", U8, [["const", 0x1b1, 8], R_ECX]]) == ["u100_4 = (uint32_t)(MEM32(c->ECX));"]
    assert tr(["STORE", None, [["const", 0x1b1, 8], R_ECX, R_EAX]]) == ["WMEM32(c->ECX, c->EAX);"]


def test_shift_out_of_range_is_zero():
    out = tr(["INT_LEFT", R_EAX, [R_EAX, ["const", 40, 1]]])
    assert "op_shl32" in out[0]


def test_relative_branch_in_insn():
    assert tr(["BRANCH", None, [["const", 2, 4]]], idx=1) == ["goto L_00401000_3;"]


def test_cbranch_absolute():
    assert tr(["CBRANCH", None, [["ram", 0x401010, 4], R_CF]]) == ["if (c->CF) { goto L_00401010; }"]


def test_call_direct_and_indirect():
    assert tr(["CALL", None, [["ram", 0x402000, 4]]]) == ["f_00402000(c);"]
    assert tr(["CALLIND", None, [R_EAX]]) == ["dispatch(c, c->EAX);"]


def test_return_checks_address():
    assert tr(["RETURN", None, [["register", 0x284, 4]]]) == ["RET_CHECK(c, c->EIP, ra); return;"]


def test_float_round_is_rc_aware():
    out = tr(["FLOAT_ROUND", ["unique", 0x200, 10], [["register", 0x1100, 10]]])
    assert out == ["u200_10 = (double)(x87_round(c, c->ST0));"]


def test_float_add_on_32bit_bits():
    out = tr(["FLOAT_ADD", ["unique", 0x10, 4], [["unique", 0x20, 4], ["unique", 0x30, 4]]])
    assert out == ["u10_4 = (uint32_t)(b32f((float)((f32b(u20_4) + f32b(u30_4)))));"]


def test_unknown_userop_is_error():
    with pytest.raises(GenError):
        OpTranslator(RegFile(REGS), ["segment", "LOCK", "weirdop"], Ctx()).translate(
            ["CALLOTHER", None, [["const", 2, 4]]], 0)


def test_lock_userop_is_call():
    assert tr(["CALLOTHER", None, [["const", 1, 4]]]) == ["uo_LOCK(c);"]
```

Run: `.venv/bin/pytest tests/py/test_ops.py -v`
Expected: FAIL, `ModuleNotFoundError: tools.recomp.ops`.

- [ ] **Step 2: Реализовать ops.py**

`tools/recomp/ops.py`:
```python
from .regs import CTYPE, RegError


class GenError(Exception):
    pass


KNOWN_USEROPS = {"LOCK", "UNLOCK", "segment", "cpuid", "rdtsc"}

SIGNED = {1: "int8_t", 2: "int16_t", 4: "int32_t", 8: "int64_t"}

BIN = {
    "INT_ADD": "+", "INT_SUB": "-", "INT_MULT": "*", "INT_AND": "&", "INT_OR": "|", "INT_XOR": "^",
}
CMP_U = {"INT_EQUAL": "==", "INT_NOTEQUAL": "!=", "INT_LESS": "<", "INT_LESSEQUAL": "<="}
CMP_S = {"INT_SLESS": "<", "INT_SLESSEQUAL": "<="}
BOOL = {"BOOL_AND": "&", "BOOL_OR": "|", "BOOL_XOR": "^"}
FBIN = {"FLOAT_ADD": "+", "FLOAT_SUB": "-", "FLOAT_MULT": "*", "FLOAT_DIV": "/"}
FCMP = {"FLOAT_EQUAL": "==", "FLOAT_NOTEQUAL": "!=", "FLOAT_LESS": "<", "FLOAT_LESSEQUAL": "<="}


class OpTranslator:
    def __init__(self, regfile, userops, ctx):
        self.rf = regfile
        self.userops = userops
        self.ctx = ctx

    # --- varnodes -------------------------------------------------------
    def ty(self, vn):
        t = CTYPE.get(vn[2])
        if t is None:
            raise GenError("размер varnode %d не поддерживается: %r" % (vn[2], vn))
        return t

    def rd(self, vn):
        space, off, size = vn
        if space == "const":
            if size == 10:
                raise GenError("константа размера 10")
            return "(%s)0x%xu" % (self.ty(vn), off & ((1 << (size * 8)) - 1))
        if space == "register":
            try:
                return self.rf.read(off, size)
            except RegError as e:
                raise GenError(str(e))
        if space == "unique":
            self.ctx.uses_unique(off, size)
            return "u%x_%d" % (off, size)
        if space == "ram":
            return self.load_expr(size, "(uint32_t)0x%xu" % off)
        raise GenError("пространство %s" % space)

    def wr(self, vn, expr):
        space, off, size = vn
        if space == "register":
            try:
                return self.rf.write(off, size, expr)
            except RegError as e:
                raise GenError(str(e))
        if space == "unique":
            self.ctx.uses_unique(off, size)
            return "u%x_%d = (%s)(%s);" % (off, size, self.ty(vn), expr)
        if space == "ram":
            return self.store_stmt(size, "(uint32_t)0x%xu" % off, expr)
        raise GenError("запись в пространство %s" % space)

    def load_expr(self, size, addr):
        if size == 10:
            return "f80_load(%s)" % addr
        if size not in (1, 2, 4, 8):
            raise GenError("LOAD размера %d" % size)
        return "MEM%d(%s)" % (size * 8, addr)

    def store_stmt(self, size, addr, val):
        if size == 10:
            return "f80_store(%s, %s);" % (addr, val)
        if size not in (1, 2, 4, 8):
            raise GenError("STORE размера %d" % size)
        return "WMEM%d(%s, %s);" % (size * 8, addr, val)

    def fval(self, vn):
        """Значение varnode как плавающее (double/float выражение)."""
        e = self.rd(vn)
        if vn[2] == 10:
            return e
        if vn[2] == 4:
            return "f32b(%s)" % e
        if vn[2] == 8:
            return "f64b(%s)" % e
        raise GenError("float размера %d" % vn[2])

    def fout(self, vn, expr):
        if vn[2] == 10:
            return self.wr(vn, expr)
        if vn[2] == 4:
            return self.wr(vn, "b32f((float)(%s))" % expr)
        if vn[2] == 8:
            return self.wr(vn, "b64f((double)(%s))" % expr)
        raise GenError("float-выход размера %d" % vn[2])

    def target(self, vn, idx):
        """Цель BRANCH/CBRANCH: относительная внутри инструкции или абсолютная."""
        if vn[0] == "const":
            rel = vn[1]
            if rel >= 1 << 63:
                rel -= 1 << 64
            return "goto %s;" % self.ctx.label(self.ctx.insn["a"], idx + rel)
        if vn[0] == "ram":
            return self.ctx.branch(vn[1])
        raise GenError("цель перехода %r" % (vn,))

    # --- ops -----------------------------------------------------------
    def translate(self, op, idx):
        name, out, ins = op
        t = self.ty(out) if out is not None and out[2] != 10 else None
        r = self.rd

        if name == "COPY":
            return [self.wr(out, r(ins[0]))]
        if name == "LOAD":
            return [self.wr(out, self.load_expr(out[2], r(ins[1])))]
        if name == "STORE":
            return [self.store_stmt(ins[2][2], r(ins[1]), r(ins[2]))]
        if name in BIN:
            return [self.wr(out, "(%s)((%s)%s %s (%s)%s)" % (t, t, r(ins[0]), BIN[name], t, r(ins[1])))]
        if name in CMP_U:
            ti = self.ty(ins[0])
            return [self.wr(out, "(uint8_t)((%s)%s %s (%s)%s)" % (ti, r(ins[0]), CMP_U[name], ti, r(ins[1])))]
        if name in CMP_S:
            ts = SIGNED[ins[0][2]]
            return [self.wr(out, "(uint8_t)((%s)%s %s (%s)%s)" % (ts, r(ins[0]), CMP_S[name], ts, r(ins[1])))]
        if name == "INT_CARRY":
            ti = self.ty(ins[0])
            a, b = r(ins[0]), r(ins[1])
            return [self.wr(out, "(uint8_t)((%s)((%s)%s + (%s)%s) < (%s)%s)" % (ti, ti, a, ti, b, ti, a))]
        if name in ("INT_SCARRY", "INT_SBORROW"):
            n = ins[0][2] * 8
            return [self.wr(out, "op_%s%d(%s, %s)" % ("scarry" if name == "INT_SCARRY" else "sborrow", n, r(ins[0]), r(ins[1])))]
        if name in ("INT_LEFT", "INT_RIGHT", "INT_SRIGHT"):
            n = out[2] * 8
            fn = {"INT_LEFT": "shl", "INT_RIGHT": "shr", "INT_SRIGHT": "sar"}[name]
            return [self.wr(out, "op_%s%d(%s, (uint64_t)%s)" % (fn, n, r(ins[0]), r(ins[1])))]
        if name in ("INT_DIV", "INT_REM", "INT_SDIV", "INT_SREM"):
            n = out[2] * 8
            return [self.wr(out, "op_%s%d(c, %s, %s)" % (name[4:].lower(), n, r(ins[0]), r(ins[1])))]
        if name == "INT_ZEXT":
            return [self.wr(out, "(%s)%s" % (t, r(ins[0])))]
        if name == "INT_SEXT":
            return [self.wr(out, "(%s)(%s)(%s)%s" % (t, SIGNED[out[2]], SIGNED[ins[0][2]], r(ins[0])))]
        if name == "INT_2COMP":
            return [self.wr(out, "(%s)(0u - (%s)%s)" % (t, t, r(ins[0])))]
        if name == "INT_NEGATE":
            return [self.wr(out, "(%s)(~(%s)%s)" % (t, t, r(ins[0])))]
        if name == "BOOL_NEGATE":
            return [self.wr(out, "(uint8_t)(!%s)" % r(ins[0]))]
        if name in BOOL:
            return [self.wr(out, "(uint8_t)(%s %s %s)" % (r(ins[0]), BOOL[name], r(ins[1])))]
        if name == "PIECE":
            lo_bits = ins[1][2] * 8
            return [self.wr(out, "(%s)(((%s)%s << %d) | (%s)%s)" % (t, t, r(ins[0]), lo_bits, t, r(ins[1])))]
        if name == "SUBPIECE":
            if ins[0][2] == 10:
                raise GenError("SUBPIECE от float10")
            ti = self.ty(ins[0])
            return [self.wr(out, "(%s)((%s)%s >> %d)" % (t, ti, r(ins[0]), ins[1][1] * 8))]
        if name == "POPCOUNT":
            return [self.wr(out, "(%s)__builtin_popcountll((uint64_t)%s)" % (t, r(ins[0])))]
        if name == "LZCOUNT":
            return [self.wr(out, "op_lzcount(%s, %d)" % (r(ins[0]), ins[0][2] * 8))]
        # --- float ---
        if name in FBIN:
            return [self.fout(out, "(%s %s %s)" % (self.fval(ins[0]), FBIN[name], self.fval(ins[1])))]
        if name in FCMP:
            return [self.wr(out, "(uint8_t)(%s %s %s)" % (self.fval(ins[0]), FCMP[name], self.fval(ins[1])))]
        if name == "FLOAT_NAN":
            return [self.wr(out, "(uint8_t)isnan(%s)" % self.fval(ins[0]))]
        if name == "FLOAT_NEG":
            return [self.fout(out, "(-(%s))" % self.fval(ins[0]))]
        if name in ("FLOAT_ABS", "FLOAT_SQRT", "FLOAT_CEIL", "FLOAT_FLOOR"):
            fn = {"FLOAT_ABS": "fabs", "FLOAT_SQRT": "sqrt", "FLOAT_CEIL": "ceil", "FLOAT_FLOOR": "floor"}[name]
            return [self.fout(out, "%s(%s)" % (fn, self.fval(ins[0])))]
        if name == "FLOAT_ROUND":
            return [self.fout(out, "x87_round(c, %s)" % self.fval(ins[0]))]
        if name == "INT2FLOAT":
            return [self.fout(out, "(double)(%s)%s" % (SIGNED[ins[0][2]], r(ins[0])))]
        if name == "FLOAT2FLOAT":
            return [self.fout(out, "(double)%s" % self.fval(ins[0]))]
        if name == "TRUNC":
            return [self.wr(out, "(%s)ftrunc_i%d(%s)" % (t, out[2] * 8, self.fval(ins[0])))]
        # --- control flow ---
        if name == "BRANCH":
            return [self.target(ins[0], idx)]
        if name == "CBRANCH":
            return ["if (%s) { %s }" % (r(ins[1]), self.target(ins[0], idx))]
        if name == "CALL":
            if ins[0][0] != "ram":
                raise GenError("CALL не в ram")
            return [self.ctx.call(ins[0][1])]
        if name == "CALLIND":
            return ["dispatch(c, %s);" % r(ins[0])]
        if name == "RETURN":
            return ["RET_CHECK(c, %s, ra); return;" % r(ins[0])]
        if name == "BRANCHIND":
            return self.ctx.branchind(r(ins[0]))
        if name == "CALLOTHER":
            uname = self.userops[ins[0][1]]
            if uname not in KNOWN_USEROPS:
                raise GenError("неизвестный userop %s в 0x%x" % (uname, self.ctx.insn["a"]))
            args = ", ".join(["c"] + [r(v) for v in ins[1:]])
            call = "uo_%s(%s)" % (uname, args)
            return [self.wr(out, call) if out is not None else call + ";"]
        raise GenError("опкод %s не поддерживается (0x%x %s)" % (name, self.ctx.insn["a"], self.ctx.insn["m"]))
```

Тестовый `Ctx` не имеет `branchind`; это нормально — `BRANCHIND` тестируется в задаче 6.

- [ ] **Step 3: Тесты проходят**

Run: `.venv/bin/pytest tests/py/test_ops.py -v`
Expected: 12 passed.

- [ ] **Step 4: Прогон по всей выгрузке — какие опкоды и userops реально встречаются**

Run:
```bash
python3 - <<'EOF'
import json, collections
ops = collections.Counter(); sizes = collections.Counter(); uo = collections.Counter()
names = json.load(open("re/pcode/userops.json"))
for line in open("re/pcode/insns.jsonl"):
    i = json.loads(line)
    for op in i["ops"]:
        ops[op[0]] += 1
        if op[0] == "CALLOTHER": uo[names[op[2][0][1]]] += 1
        for v in ([op[1]] if op[1] else []) + op[2]:
            sizes[v[2]] += 1
print(ops.most_common()); print(sizes); print(uo)
EOF
```
Expected: список опкодов. Каждый опкод из списка должен быть в `ops.py`; каждый userop — в `KNOWN_USEROPS`;
размеры — только 1, 2, 4, 8, 10 (и 16, если есть SSE — тогда записать, в каких функциях, и решать в задаче 6).
Если встретился неподдержанный опкод или userop — добавить его ветку в `translate`, тест в `test_ops.py`, повторить.

- [ ] **Step 5: Commit**

```bash
git add tools/recomp/ops.py tests/py/test_ops.py
git commit -m "Add P-code op to C translator"
```

---

### Task 5: Ядро рантайма: память, x87, userops, recomp.h

**Files:**
- Create: `runtime/mem.h`, `runtime/mem.c`, `runtime/x87.h`, `runtime/x87.c`, `runtime/userops.h`, `runtime/userops.c`,
  `runtime/recomp.h`, `tests/c/test_runtime_core.c`, `tests/c/test.h`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces (`runtime/mem.h`):
  - `int mem_init(void)` — резервирует окно, открывает регионы из Global Constraints; 0 — успех.
  - `uint8_t *mem_base` (внутреннее; используется только макросами).
  - `MEM8/16/32/64(a)`, `WMEM8/16/32/64(a, v)` — little-endian гостевой порядок; при `-DGUEST_HOST_BIG_ENDIAN_TEST`
    те же макросы реализованы через побайтовую сборку (эмуляция big-endian шва).
  - `void mem_read_block(uint32_t a, void *dst, uint32_t n); void mem_write_block(uint32_t a, const void *src, uint32_t n);
    void mem_fill(uint32_t a, uint8_t v, uint32_t n); uint32_t mem_strlen(uint32_t a);`
  - `uint32_t mem_host_to_guest(const void *p)` — обратный перевод для обработчика SIGSEGV (возвращает 0xffffffff вне окна).
  - `uint32_t hostobj_alloc(uint32_t size)` — бамп-аллокатор региона `0x40000000` (выравнивание 16, обнуляет).
  - `uint32_t hostobj_strdup(const char *s)`.
- Produces (`runtime/x87.h`): `float f32b(uint32_t); uint32_t b32f(float); double f64b(uint64_t); uint64_t b64f(double);
  double f80_load(uint32_t a); void f80_store(uint32_t a, double v); double x87_round(CPU *c, double v);
  int64_t ftrunc_i64(double); int32_t ftrunc_i32(double); int16_t ftrunc_i16(double);` плюс op-хелперы из `ops.py`:
  `op_scarry8/16/32/64`, `op_sborrow8/16/32/64`, `op_shl/shr/sar 8/16/32/64`, `op_div/rem/sdiv/srem 8/16/32/64(CPU*, a, b)`, `op_lzcount`.
- Produces (`runtime/userops.h`): `void uo_LOCK(CPU*); void uo_UNLOCK(CPU*); uint32_t uo_segment(CPU*, uint16_t, uint32_t);
  void uo_cpuid(CPU*, uint32_t); uint64_t uo_rdtsc(CPU*);`.
- Produces (`runtime/recomp.h`): включает всё выше плюс `dispatch.h`/`diag.h` (создаются в задаче 8; до тех пор —
  в задаче 6 используется заглушка) и макрос `RET_CHECK(c, got, expected)`.

- [ ] **Step 1: Написать падающий C-тест**

`tests/c/test.h`:
```c
#pragma once
#include <stdio.h>
#include <stdlib.h>
static int t_failed;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); t_failed = 1; } } while (0)
#define CHECK_EQ(a, b) do { unsigned long long _a = (unsigned long long)(a), _b = (unsigned long long)(b); \
    if (_a != _b) { fprintf(stderr, "%s:%d: %s == 0x%llx, expected 0x%llx\n", __FILE__, __LINE__, #a, _a, _b); t_failed = 1; } } while (0)
#define TEST_MAIN_END return t_failed
```

`tests/c/test_runtime_core.c`:
```c
#include <math.h>
#include <string.h>
#include "recomp.h"
#include "test.h"

static void test_mem_little_endian(void) {
    WMEM32(0x00400000, 0x11223344);
    CHECK_EQ(MEM8(0x00400000), 0x44);
    CHECK_EQ(MEM16(0x00400002), 0x1122);
    WMEM16(0x00400001, 0xaabb);
    CHECK_EQ(MEM32(0x00400000), 0x11aabb44);
    WMEM64(0x10000003, 0x0102030405060708ull);           /* невыровненно */
    CHECK_EQ(MEM64(0x10000003), 0x0102030405060708ull);
}

static void test_blocks_and_strings(void) {
    mem_write_block(0x10000100, "hello", 6);
    CHECK_EQ(mem_strlen(0x10000100), 5);
    char buf[6];
    mem_read_block(0x10000100, buf, 6);
    CHECK(strcmp(buf, "hello") == 0);
    uint32_t s = hostobj_strdup("abc");
    CHECK(s >= 0x40000000u && s < 0x50000000u);
    CHECK_EQ(MEM8(s + 1), 'b');
}

static void test_f80_roundtrip(void) {
    f80_store(0x10000200, 3.25);
    CHECK_EQ(MEM16(0x10000208), 0x4000);                  /* знак 0, порядок 16384 */
    CHECK(f80_load(0x10000200) == 3.25);
    f80_store(0x10000210, -0.0);
    CHECK(signbit(f80_load(0x10000210)));
}

static void test_x87_round_modes(void) {
    CPU c; memset(&c, 0, sizeof c);
    c.FPUControlWord = 0x037f;                            /* RC=00 nearest */
    CHECK(x87_round(&c, 2.5) == 2.0 && x87_round(&c, 3.5) == 4.0);
    c.FPUControlWord = 0x077f;                            /* RC=01 down */
    CHECK(x87_round(&c, -1.5) == -2.0);
    c.FPUControlWord = 0x0b7f;                            /* RC=10 up */
    CHECK(x87_round(&c, 1.1) == 2.0);
    c.FPUControlWord = 0x0f7f;                            /* RC=11 chop */
    CHECK(x87_round(&c, -1.9) == -1.0);
    CHECK_EQ((uint32_t)ftrunc_i32(1e20), 0x80000000u);   /* «неопределённое целое» */
}

static void test_flag_helpers(void) {
    CHECK_EQ(op_scarry32(0x7fffffff, 1), 1);
    CHECK_EQ(op_scarry32(1, 1), 0);
    CHECK_EQ(op_sborrow32(0x80000000, 1), 1);
    CHECK_EQ(op_shl32(1, 32), 0);
    CHECK_EQ(op_sar32(0x80000000, 40), 0xffffffff);
    CHECK_EQ(op_shr8(0x80, 7), 1);
}

int main(void) {
    CHECK(mem_init() == 0);
    test_mem_little_endian();
    test_blocks_and_strings();
    test_f80_roundtrip();
    test_x87_round_modes();
    test_flag_helpers();
    TEST_MAIN_END;
}
```

- [ ] **Step 2: Добавить цели в CMake**

Добавить в конец `CMakeLists.txt`:
```cmake
set(RUNTIME_CORE runtime/mem.c runtime/x87.c runtime/userops.c runtime/cpu_regs.c)
add_library(rt_core STATIC ${RUNTIME_CORE})
target_include_directories(rt_core PUBLIC runtime)
target_link_libraries(rt_core PUBLIC m)

add_executable(test_runtime_core tests/c/test_runtime_core.c)
target_link_libraries(test_runtime_core rt_core)
add_test(NAME runtime_core COMMAND test_runtime_core)

add_executable(test_runtime_core_be tests/c/test_runtime_core.c ${RUNTIME_CORE})
target_include_directories(test_runtime_core_be PRIVATE runtime)
target_compile_definitions(test_runtime_core_be PRIVATE GUEST_HOST_BIG_ENDIAN_TEST)
target_link_libraries(test_runtime_core_be m)
add_test(NAME runtime_core_be COMMAND test_runtime_core_be)
```

Run: `cmake -S . -B build/cmake >/dev/null && cmake --build build/cmake --target test_runtime_core 2>&1 | tail -3`
Expected: ошибка компиляции `recomp.h: file not found`.

- [ ] **Step 3: Реализовать mem.h / mem.c**

`runtime/mem.h`:
```c
#pragma once
#include <stdint.h>
#include <string.h>

extern uint8_t *mem_base;

int mem_init(void);
void mem_read_block(uint32_t a, void *dst, uint32_t n);
void mem_write_block(uint32_t a, const void *src, uint32_t n);
void mem_fill(uint32_t a, uint8_t v, uint32_t n);
uint32_t mem_strlen(uint32_t a);
uint32_t mem_host_to_guest(const void *p);
uint32_t hostobj_alloc(uint32_t size);
uint32_t hostobj_strdup(const char *s);

#define G2H(a) (mem_base + (uint32_t)(a))

#if defined(GUEST_HOST_BIG_ENDIAN_TEST)
/* Шов для big-endian хостов (Wii): гостевой порядок собирается побайтово. */
static inline uint8_t  MEM8(uint32_t a) { return G2H(a)[0]; }
static inline uint16_t MEM16(uint32_t a) { const uint8_t *p = G2H(a); return (uint16_t)(p[0] | p[1] << 8); }
static inline uint32_t MEM32(uint32_t a) { const uint8_t *p = G2H(a); return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint64_t MEM64(uint32_t a) { return (uint64_t)MEM32(a) | (uint64_t)MEM32(a + 4) << 32; }
static inline void WMEM8(uint32_t a, uint8_t v) { G2H(a)[0] = v; }
static inline void WMEM16(uint32_t a, uint16_t v) { uint8_t *p = G2H(a); p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void WMEM32(uint32_t a, uint32_t v) { uint8_t *p = G2H(a); p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static inline void WMEM64(uint32_t a, uint64_t v) { WMEM32(a, (uint32_t)v); WMEM32(a + 4, (uint32_t)(v >> 32)); }
#else
static inline uint8_t  MEM8(uint32_t a) { return G2H(a)[0]; }
static inline uint16_t MEM16(uint32_t a) { uint16_t v; memcpy(&v, G2H(a), 2); return v; }
static inline uint32_t MEM32(uint32_t a) { uint32_t v; memcpy(&v, G2H(a), 4); return v; }
static inline uint64_t MEM64(uint32_t a) { uint64_t v; memcpy(&v, G2H(a), 8); return v; }
static inline void WMEM8(uint32_t a, uint8_t v) { G2H(a)[0] = v; }
static inline void WMEM16(uint32_t a, uint16_t v) { memcpy(G2H(a), &v, 2); }
static inline void WMEM32(uint32_t a, uint32_t v) { memcpy(G2H(a), &v, 4); }
static inline void WMEM64(uint32_t a, uint64_t v) { memcpy(G2H(a), &v, 8); }
#endif
```

`runtime/mem.c`:
```c
#include "mem.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

uint8_t *mem_base;
static uint32_t hostobj_next = 0x40000000u;

static int open_region(uint32_t start, uint32_t end) {
    return mprotect(mem_base + start, (size_t)(end - start), PROT_READ | PROT_WRITE);
}

int mem_init(void) {
    if (mem_base) return 0;
    void *p = mmap(NULL, (size_t)1 << 32, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap 4GiB"); return -1; }
    mem_base = p;
    if (open_region(0x00010000u, 0x00012000u)) return -1;   /* TEB + PEB */
    if (open_region(0x00100000u, 0x00200000u)) return -1;   /* стек */
    if (open_region(0x00400000u, 0x006fa000u)) return -1;   /* образ */
    if (open_region(0x10000000u, 0x40000000u)) return -1;   /* кучи */
    if (open_region(0x40000000u, 0x50000000u)) return -1;   /* объекты хоста */
    return 0;
}

void mem_read_block(uint32_t a, void *dst, uint32_t n) { memcpy(dst, G2H(a), n); }
void mem_write_block(uint32_t a, const void *src, uint32_t n) { memcpy(G2H(a), src, n); }
void mem_fill(uint32_t a, uint8_t v, uint32_t n) { memset(G2H(a), v, n); }
uint32_t mem_strlen(uint32_t a) { return (uint32_t)strlen((const char *)G2H(a)); }

uint32_t mem_host_to_guest(const void *p) {
    const uint8_t *q = p;
    if (!mem_base || q < mem_base || q >= mem_base + ((size_t)1 << 32)) return 0xffffffffu;
    return (uint32_t)(q - mem_base);
}

uint32_t hostobj_alloc(uint32_t size) {
    uint32_t a = (hostobj_next + 15u) & ~15u;
    if ((uint64_t)a + size > 0x50000000u) { fprintf(stderr, "hostobj: out of space\n"); abort(); }
    hostobj_next = a + size;
    mem_fill(a, 0, size);
    return a;
}

uint32_t hostobj_strdup(const char *s) {
    uint32_t n = (uint32_t)strlen(s) + 1, a = hostobj_alloc(n);
    mem_write_block(a, s, n);
    return a;
}
```

- [ ] **Step 4: Реализовать x87.h / x87.c**

`runtime/x87.h`:
```c
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "cpu_regs.h"

static inline float f32b(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static inline uint32_t b32f(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
static inline double f64b(uint64_t b) { double f; memcpy(&f, &b, 8); return f; }
static inline uint64_t b64f(double f) { uint64_t b; memcpy(&b, &f, 8); return b; }

double f80_load(uint32_t a);
void f80_store(uint32_t a, double v);
double x87_round(CPU *c, double v);
int64_t ftrunc_i64(double v);
int32_t ftrunc_i32(double v);
int16_t ftrunc_i16(double v);
void fatal_div0(CPU *c);

#define DEF_FLAGS(N, U, S) \
    static inline uint8_t op_scarry##N(U a, U b) { U r = (U)(a + b); return (uint8_t)((((a ^ r) & (b ^ r)) >> (N - 1)) & 1); } \
    static inline uint8_t op_sborrow##N(U a, U b) { U r = (U)(a - b); return (uint8_t)((((a ^ b) & (a ^ r)) >> (N - 1)) & 1); } \
    static inline U op_shl##N(U a, uint64_t s) { return s >= N ? 0 : (U)(a << s); } \
    static inline U op_shr##N(U a, uint64_t s) { return s >= N ? 0 : (U)(a >> s); } \
    static inline U op_sar##N(U a, uint64_t s) { return (U)((S)a >> (s >= N ? N - 1 : s)); } \
    static inline U op_div##N(CPU *c, U a, U b) { if (!b) fatal_div0(c); return (U)(a / b); } \
    static inline U op_rem##N(CPU *c, U a, U b) { if (!b) fatal_div0(c); return (U)(a % b); } \
    static inline U op_sdiv##N(CPU *c, U a, U b) { if (!b) fatal_div0(c); return (U)((S)a / (S)b); } \
    static inline U op_srem##N(CPU *c, U a, U b) { if (!b) fatal_div0(c); return (U)((S)a % (S)b); }
DEF_FLAGS(8, uint8_t, int8_t)
DEF_FLAGS(16, uint16_t, int16_t)
DEF_FLAGS(32, uint32_t, int32_t)
DEF_FLAGS(64, uint64_t, int64_t)
#undef DEF_FLAGS

static inline uint64_t op_lzcount(uint64_t v, int bits) {
    int n = 0;
    for (int i = bits - 1; i >= 0 && !((v >> i) & 1); i--) n++;
    return (uint64_t)n;
}
```

`runtime/x87.c`:
```c
#include "x87.h"
#include <fenv.h>
#include <stdio.h>
#include <stdlib.h>
#include "mem.h"

void fatal_div0(CPU *c) {
    (void)c;
    fprintf(stderr, "fatal: integer division by zero in guest\n");
    abort();
}

double f80_load(uint32_t a) {
    uint64_t mant = MEM64(a);
    uint16_t se = MEM16(a + 8);
    int sign = se >> 15, exp = se & 0x7fff;
    double v;
    if (exp == 0 && mant == 0) v = 0.0;
    else if (exp == 0x7fff) v = (mant << 1) ? NAN : INFINITY;
    else v = ldexp((double)mant, exp - 16383 - 63);
    return sign ? -v : v;
}

void f80_store(uint32_t a, double v) {
    uint16_t se = signbit(v) ? 0x8000 : 0;
    uint64_t mant = 0;
    if (isnan(v)) { se |= 0x7fff; mant = 0xc000000000000000ull; }
    else if (isinf(v)) { se |= 0x7fff; mant = 0x8000000000000000ull; }
    else if (v != 0.0) {
        int e;
        double m = frexp(fabs(v), &e);            /* m в [0.5, 1) */
        mant = (uint64_t)ldexp(m, 64);
        se |= (uint16_t)(e - 1 + 16383);
    }
    WMEM64(a, mant);
    WMEM16(a + 8, se);
}

double x87_round(CPU *c, double v) {
    switch ((c->FPUControlWord >> 10) & 3) {
    case 0: return nearbyint(v);                 /* режим хоста по умолчанию — к ближайшему чётному */
    case 1: return floor(v);
    case 2: return ceil(v);
    default: return trunc(v);
    }
}

int64_t ftrunc_i64(double v) { return (isnan(v) || v >= 9223372036854775808.0 || v < -9223372036854775808.0) ? INT64_MIN : (int64_t)v; }
int32_t ftrunc_i32(double v) { return (isnan(v) || v >= 2147483648.0 || v < -2147483648.0) ? INT32_MIN : (int32_t)v; }
int16_t ftrunc_i16(double v) { return (isnan(v) || v >= 32768.0 || v < -32768.0) ? INT16_MIN : (int16_t)v; }
```

- [ ] **Step 5: Реализовать userops и recomp.h**

`runtime/userops.h`:
```c
#pragma once
#include <stdint.h>
#include "cpu_regs.h"
void uo_LOCK(CPU *c);
void uo_UNLOCK(CPU *c);
uint32_t uo_segment(CPU *c, uint16_t seg, uint32_t off);
void uo_cpuid(CPU *c, uint32_t leaf);
uint64_t uo_rdtsc(CPU *c);
```

`runtime/userops.c`:
```c
#include "userops.h"
#include <time.h>

void uo_LOCK(CPU *c) { (void)c; }
void uo_UNLOCK(CPU *c) { (void)c; }
uint32_t uo_segment(CPU *c, uint16_t seg, uint32_t off) { (void)c; (void)seg; return off; }

void uo_cpuid(CPU *c, uint32_t leaf) {
    /* Pentium II: GenuineIntel, family 6. */
    if (leaf == 0) { c->EAX = 1; c->EBX = 0x756e6547; c->EDX = 0x49656e69; c->ECX = 0x6c65746e; }
    else { c->EAX = 0x652; c->EBX = 0; c->ECX = 0; c->EDX = 0x0080a9ff; }
}

uint64_t uo_rdtsc(CPU *c) {
    (void)c;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 300000000ull + (uint64_t)ts.tv_nsec * 3 / 10;
}
```

`runtime/recomp.h`:
```c
#pragma once
/* Единственный заголовок, который включает сгенерированный код. */
#include <math.h>
#include <stdint.h>
#include "cpu_regs.h"
#include "mem.h"
#include "x87.h"
#include "userops.h"
#if __has_include("dispatch.h")
#include "dispatch.h"
#include "diag.h"
#endif
```

- [ ] **Step 6: Тесты проходят в обоих вариантах памяти**

Run: `cmake -S . -B build/cmake >/dev/null && cmake --build build/cmake -j 2>&1 | grep -E 'error|warning: impl' ; (cd build/cmake && ctest --output-on-failure)`
Expected: `runtime_core` и `runtime_core_be` Passed.

- [ ] **Step 7: Commit**

```bash
git add CMakeLists.txt runtime/mem.h runtime/mem.c runtime/x87.h runtime/x87.c runtime/userops.h runtime/userops.c runtime/recomp.h tests/c/test.h tests/c/test_runtime_core.c
git commit -m "Add runtime core: guest memory arena, x87 helpers, userops"
```

---

### Task 6: Генерация функций, модулей и таблицы диспетчера

**Files:**
- Create: `tools/recomp/emit.py`, `tests/py/test_emit.py`, `runtime/dispatch.h` (только объявления, реализация — задача 8),
  `runtime/diag.h` (только объявления)
- Modify: `CMakeLists.txt`, `docs/superpowers/specs/2026-11-29-recompiler-design.md` (абзац про `FIST`)

**Interfaces:**
- Consumes: `Model`, `RegFile`, `OpTranslator`.
- Produces:
  - `emit.generate(pcode_dir:str, out_dir:str, extra_args:list)` — пишет `out_dir/<module>.c`, `out_dir/funcs.h`,
    `out_dir/dispatch_table.c`, `out_dir/report.txt`; пишет файл, только если содержимое изменилось.
  - `emit.FunctionEmitter(model, regfile, func, insns:list, overrides:set).emit() -> str` — C-текст одной функции.
  - `emit.generate_snippets(pcode_dir, list_file, out_c)` — для тестов задачи 7: файл со строками `start end name`
    (hex адреса), на выходе C с функциями `void snip_<name>(CPU *c)`, исполняющими инструкции `[start, end)` и выходящими на `end`.
  - Имена: функция гостя `f_%08x`; метки `L_%08x` и `L_%08x_%d`; локальная переменная адреса возврата `ra`.
  - `dispatch_table.c`: `const GuestFn g_guest_fns[] = {{0x402000u, f_00402000}, ...}; const unsigned g_guest_fn_count = N;`
    отсортировано по адресу.
  - Модуль: имя блока памяти функции (`COBJECT_` и т. д., без точек, `.text` → `text_<NN>` по 64 КБ).
  - `runtime/dispatch.h`: `typedef void (*GuestFnPtr)(CPU *); typedef struct { uint32_t addr; GuestFnPtr fn; } GuestFn;
    void dispatch(CPU *c, uint32_t addr); uint32_t guest_call(CPU *c, uint32_t fn, int argc, const uint32_t *args, int cdecl);
    extern const GuestFn g_guest_fns[]; extern const unsigned g_guest_fn_count; #define GUEST_RETURN 0xf0000000u`
  - `runtime/diag.h`: `void fatal(CPU *c, const char *fmt, ...) __attribute__((noreturn)); void diag_ret_mismatch(CPU *c, uint32_t got, uint32_t expected);
    void diag_enter(uint32_t fn); void diag_leave(void); extern int g_check_returns;`
    `#define RET_CHECK(c, got, expected) do { if (g_check_returns && (uint32_t)(got) != (uint32_t)(expected)) diag_ret_mismatch((c), (got), (expected)); } while (0)`
    `#define FN_ENTER(a) diag_enter(a)` и `#define FN_LEAVE() diag_leave()`.

Правила генерации функции (из спецификации):
1. Пролог: `void f_X(CPU *c) { uint32_t ra = MEM32(c->ESP); FN_ENTER(0xX);` и объявления unique-переменных.
2. Инструкции в порядке адреса, каждая с меткой `L_%08x:`; после ops — метка `L_%08x_<nops>:`.
3. Если следующая выданная инструкция не начинается с `a + n`, после инструкции вывести переход на `a + n`
   через `branch(a+n)` (см. п. 4).
4. `branch(t)`: `t` — метка этой функции → `goto L_t;`; `t` — вход функции → `{ FN_LEAVE(); f_t(c); return; }`
   (вызываемый сам сделает свой RETURN — это хвостовой вызов); иначе → `{ FN_LEAVE(); dispatch(c, 0xt); return; }`.
5. `call(t)`: вход функции и не в overrides → `f_t(c);`; иначе `dispatch(c, 0xt);`.
6. `branchind(expr)`: если у инструкции есть `flows`: `{ uint32_t t_ = expr; switch (t_) { case 0xA: <branch(A)> ... default: FN_LEAVE(); dispatch(c, t_); return; } }`;
   иначе `{ FN_LEAVE(); dispatch(c, expr); return; }`.
7. `RETURN` перед `return` должен вызвать `FN_LEAVE()` — `OpTranslator` выдаёт `RET_CHECK(...); return;`, эмиттер заменяет
   `return;` на `FN_LEAVE(); return;` при сборке текста.
8. В конце тела: `fatal(c, "fell off end of 0x%08x", 0xX);` и `}`.
9. Ошибка `GenError` в функции не останавливает генерацию: тело функции заменяется на
   `{ fatal(c, "not generated: 0xX: <сообщение>"); }`, сообщение пишется в `report.txt`.

- [ ] **Step 1: Написать падающие тесты**

`tests/py/test_emit.py`:
```python
from tools.recomp.emit import FunctionEmitter
from tools.recomp.regs import RegFile

REGS = [
    {"name": "EAX", "offset": 0, "size": 4, "base": "EAX"},
    {"name": "ESP", "offset": 0x10, "size": 4, "base": "ESP"},
    {"name": "EIP", "offset": 0x284, "size": 4, "base": "EIP"},
    {"name": "ZF", "offset": 0x206, "size": 1, "base": "ZF"},
]


class FakeModel:
    def __init__(self, entries, userops=("LOCK",)):
        self.entries = set(entries)
        self.userops = list(userops)


def emit(insns, entries=(0x401000, 0x402000), overrides=()):
    func = {"entry": 0x401000, "name": "t", "block": ".text", "ranges": [[0x401000, 0x401100]]}
    return FunctionEmitter(FakeModel(entries), RegFile(REGS), func, insns, set(overrides)).emit()


RET = {"a": 0x401005, "n": 1, "m": "RET", "f": 0x401000,
       "ops": [["COPY", ["register", 0x284, 4], [["register", 0x10, 4]]],
               ["RETURN", None, [["register", 0x284, 4]]]]}


def test_prologue_and_return():
    src = emit([RET])
    assert "void f_00401000(CPU *c) {" in src
    assert "uint32_t ra = MEM32(c->ESP);" in src
    assert "L_00401005:" in src
    assert "RET_CHECK(c, c->EIP, ra); FN_LEAVE(); return;" in src


def test_direct_call_and_tail_jump():
    call = {"a": 0x401000, "n": 5, "m": "CALL", "f": 0x401000, "ops": [["CALL", None, [["ram", 0x402000, 4]]]]}
    jmp = {"a": 0x401005, "n": 5, "m": "JMP", "f": 0x401000, "ops": [["BRANCH", None, [["ram", 0x402000, 4]]]]}
    src = emit([call, jmp])
    assert "f_00402000(c);" in src
    assert "{ FN_LEAVE(); f_00402000(c); return; }" in src


def test_override_call_goes_through_dispatch():
    call = {"a": 0x401000, "n": 5, "m": "CALL", "f": 0x401000, "ops": [["CALL", None, [["ram", 0x402000, 4]]]]}
    assert "dispatch(c, 0x402000u);" in emit([call, RET], overrides=[0x402000])


def test_gap_inserts_fallthrough_jump():
    nop = {"a": 0x401000, "n": 1, "m": "NOP", "f": 0x401000, "ops": []}
    src = emit([nop, RET])                       # 0x401001 нет → переход наружу
    assert "dispatch(c, 0x401001u)" in src


def test_branchind_switch():
    bi = {"a": 0x401000, "n": 5, "m": "JMP", "f": 0x401000,
          "ops": [["BRANCHIND", None, [["register", 0, 4]]]], "flows": [0x401005, 0x403000]}
    src = emit([bi, RET])
    assert "switch (t_)" in src
    assert "case 0x401005u: goto L_00401005;" in src
    assert "case 0x403000u: { FN_LEAVE(); dispatch(c, 0x403000u); return; }" in src


def test_generation_error_becomes_fatal_stub():
    bad = {"a": 0x401000, "n": 1, "m": "BAD", "f": 0x401000, "ops": [["NOT_AN_OP", None, []]]}
    src = emit([bad])
    assert 'fatal(c, "not generated: 0x00401000' in src
```

Run: `.venv/bin/pytest tests/py/test_emit.py -v`
Expected: FAIL, нет модуля `emit`.

- [ ] **Step 2: Реализовать emit.py**

`tools/recomp/emit.py`:
```python
import os
import re

from .model import Model
from .ops import GenError, OpTranslator
from .regs import CTYPE, RegFile


class FunctionEmitter:
    def __init__(self, model, regfile, func, insns, overrides):
        self.model = model
        self.rf = regfile
        self.func = func
        self.insns = insns
        self.overrides = overrides
        self.addrs = {i["a"] for i in insns}
        self.uniques = set()
        self.insn = None

    # --- контекст для OpTranslator ---
    def label(self, addr, idx=None):
        return "L_%08x" % addr if idx is None else "L_%08x_%d" % (addr, idx)

    def uses_unique(self, off, size):
        self.uniques.add((off, size))

    def branch(self, t):
        if t in self.addrs:
            return "goto L_%08x;" % t
        if t in self.model.entries and t not in self.overrides:
            return "{ FN_LEAVE(); f_%08x(c); return; }" % t
        return "{ FN_LEAVE(); dispatch(c, 0x%xu); return; }" % t

    def call(self, t):
        if t in self.model.entries and t not in self.overrides:
            return "f_%08x(c);" % t
        return "dispatch(c, 0x%xu);" % t

    def branchind(self, expr):
        flows = self.insn.get("flows") or []
        if not flows:
            return ["{ FN_LEAVE(); dispatch(c, %s); return; }" % expr]
        lines = ["{ uint32_t t_ = %s; switch (t_) {" % expr]
        for t in sorted(set(flows)):
            lines.append("  case 0x%xu: %s" % (t, self.branch(t)))
        lines.append("  default: FN_LEAVE(); dispatch(c, t_); return; } }")
        return lines

    # --- генерация ---
    def body(self):
        tr = OpTranslator(self.rf, self.model.userops, self)
        out = []
        for k, ins in enumerate(self.insns):
            self.insn = ins
            out.append("L_%08x: /* %s */" % (ins["a"], ins["m"]))
            for idx, op in enumerate(ins["ops"]):
                out.append("L_%08x_%d:" % (ins["a"], idx))
                for line in tr.translate(op, idx):
                    out.append("  " + _fix_return(line))
            out.append("L_%08x_%d: ;" % (ins["a"], len(ins["ops"])))
            nxt = self.insns[k + 1]["a"] if k + 1 < len(self.insns) else None
            fall = ins["a"] + ins["n"]
            if nxt != fall:
                out.append("  " + self.branch(fall))
        return out

    def emit(self):
        e = self.func["entry"]
        head = ["void f_%08x(CPU *c) {" % e, "  uint32_t ra = MEM32(c->ESP);", "  FN_ENTER(0x%xu);" % e]
        try:
            body = self.body()
        except GenError as err:
            self.error = str(err)
            msg = re.sub(r'["\\]', "'", str(err))
            return "void f_%08x(CPU *c) { fatal(c, \"not generated: 0x%08x: %s\"); }\n" % (e, e, msg)
        decls = []
        for off, size in sorted(self.uniques):
            decls.append("  %s u%x_%d = 0;" % (CTYPE[size], off, size))
        tail = ['  fatal(c, "fell off end of 0x%08x");' % e, "}", ""]
        return "\n".join(head + decls + body + tail)


def _fix_return(line):
    return line.replace("ra); return;", "ra); FN_LEAVE(); return;")


def module_name(func):
    blk = func["block"]
    if blk == ".text":
        return "text_%02d" % ((func["entry"] - 0x406000) // 0x10000)
    return re.sub(r"[^A-Za-z0-9_]", "_", blk).strip("_") or "misc"


def write_if_changed(path, text):
    if os.path.exists(path) and open(path).read() == text:
        return False
    open(path, "w").write(text)
    return True


def generate(pcode_dir, out_dir, extra):
    overrides = set()
    if "--overrides" in extra:
        path = extra[extra.index("--overrides") + 1]
        overrides = {int(l.split()[0], 16) for l in open(path) if l.strip() and not l.startswith("#")}
    model = Model(pcode_dir)
    rf = RegFile(model.registers)
    by_func = model.insns_by_function()
    os.makedirs(out_dir, exist_ok=True)
    modules, errors = {}, []
    for func in model.functions:
        insns = by_func.get(func["entry"], [])
        fe = FunctionEmitter(model, rf, func, insns, overrides)
        src = fe.emit()
        if getattr(fe, "error", None):
            errors.append("0x%08x %s: %s" % (func["entry"], func["name"], fe.error))
        modules.setdefault(module_name(func), []).append(src)
    changed = 0
    for mod, srcs in modules.items():
        text = '#include "recomp.h"\n#include "funcs.h"\n\n' + "\n".join(srcs)
        changed += write_if_changed(os.path.join(out_dir, mod + ".c"), text)
    entries = sorted(model.entries)
    protos = "".join("void f_%08x(CPU *c);\n" % e for e in entries)
    write_if_changed(os.path.join(out_dir, "funcs.h"), '#pragma once\n#include "recomp.h"\n' + protos)
    table = ['#include "funcs.h"', "const GuestFn g_guest_fns[] = {"]
    table += ["  {0x%xu, f_%08x}," % (e, e) for e in entries]
    table += ["};", "const unsigned g_guest_fn_count = %d;" % len(entries), ""]
    write_if_changed(os.path.join(out_dir, "dispatch_table.c"), "\n".join(table))
    report = ["functions: %d" % len(entries), "modules: %d" % len(modules), "errors: %d" % len(errors)] + errors
    open(os.path.join(out_dir, "report.txt"), "w").write("\n".join(report) + "\n")
    print("gen: %d functions, %d modules (%d changed), %d errors" % (len(entries), len(modules), changed, len(errors)))


def generate_snippets(pcode_dir, list_file, out_c):
    model = Model(pcode_dir)
    rf = RegFile(model.registers)
    insns = {}
    for lst in model.insns_by_function().values():
        for i in lst:
            insns[i["a"]] = i
    parts = ['#include "recomp.h"', "#include <stdio.h>",
             "void dispatch(CPU *c, uint32_t a) { (void)c; fprintf(stderr, \"snippet dispatch 0x%x\\n\", a); }", ""]
    for line in open(list_file):
        if not line.strip():
            continue
        start, end, name = line.split()
        start, end = int(start, 16), int(end, 16)
        chunk, a = [], start
        while a < end:
            chunk.append(insns[a])
            a += insns[a]["n"]
        func = {"entry": start, "name": name, "block": "snip", "ranges": [[start, end]]}
        fe = FunctionEmitter(model, rf, func, chunk, set())
        fe.model = _SnippetModel(model)          # переходы наружу не уходят в настоящие функции
        src = fe.emit()
        src = src.replace("void f_%08x(CPU *c)" % start, "void snip_%s(CPU *c)" % name)
        src = src.replace("{ FN_LEAVE(); dispatch(c, 0x%xu); return; }" % end, "{ FN_LEAVE(); return; }")
        parts.append(src)
    open(out_c, "w").write("\n".join(parts))


class _SnippetModel:
    def __init__(self, model):
        self.entries = set()
        self.userops = model.userops
```


- [ ] **Step 3: Заголовки dispatch.h и diag.h (объявления)**

`runtime/dispatch.h`:
```c
#pragma once
#include <stdint.h>
#include "cpu_regs.h"

#define GUEST_RETURN 0xf0000000u
typedef void (*GuestFnPtr)(CPU *c);
typedef struct { uint32_t addr; GuestFnPtr fn; } GuestFn;
extern const GuestFn g_guest_fns[];
extern const unsigned g_guest_fn_count;

void dispatch(CPU *c, uint32_t addr);
uint32_t guest_call(CPU *c, uint32_t fn, int argc, const uint32_t *args, int cdecl);
```

`runtime/diag.h`:
```c
#pragma once
#include <stdint.h>
#include "cpu_regs.h"

extern int g_check_returns;
extern int g_trace_calls;
void fatal(CPU *c, const char *fmt, ...) __attribute__((noreturn, format(printf, 2, 3)));
void diag_ret_mismatch(CPU *c, uint32_t got, uint32_t expected);
void diag_enter(uint32_t fn);
void diag_leave(void);
void diag_install_signal_handlers(CPU *c);
void diag_note_import(const char *name);

#define RET_CHECK(c, got, expected) do { if (g_check_returns && (uint32_t)(got) != (uint32_t)(expected)) diag_ret_mismatch((c), (got), (expected)); } while (0)
#define FN_ENTER(a) diag_enter(a)
#define FN_LEAVE() diag_leave()
```

- [ ] **Step 4: Тесты генератора проходят**

Run: `.venv/bin/pytest tests/py/test_emit.py tests/py/test_ops.py -v`
Expected: все passed.

- [ ] **Step 5: Сгенерировать весь exe и проверить, что C компилируется**

Добавить в `CMakeLists.txt`:
```cmake
file(GLOB GEN_SOURCES CONFIGURE_DEPENDS ${GEN_DIR}/*.c)
if(GEN_SOURCES)
  add_library(gen STATIC ${GEN_SOURCES})
  target_include_directories(gen PUBLIC runtime ${GEN_DIR})
  target_compile_options(gen PRIVATE -O1 -w)
  set_source_files_properties(${GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "-O1;-w")
endif()
```

Run:
```bash
python3 -m tools.recomp gen re/pcode build/gen
head -3 build/gen/report.txt
cmake -S . -B build/cmake >/dev/null && time cmake --build build/cmake --target gen -j 2>&1 | grep -E 'error' | head
```
Expected: `gen: ~3100 functions, ~45 modules, N errors`; `report.txt` показывает число ошибок; сборка `gen` без `error`.
Ошибки генерации из `report.txt` разобрать: если это опкод/размер, который можно поддержать, — добавить в `ops.py`
с тестом и повторить. Оставшиеся (например SSE, MMX) записать в `report.txt` и не трогать: такие функции падают
только если их вызовут.

- [ ] **Step 6: Обновить спецификацию про FIST**

В `docs/superpowers/specs/2026-11-29-recompiler-design.md` в абзаце «**`FIST`/`FISTP` переводятся особо.**» заменить
предложение «Генератор распознаёт инструкции `FIST`/`FISTP` по мнемонике и вместо их P-code вызывает хелпер
`fist(c, value, size)`, который округляет по RC из `FPUControlWord`.» на
«Генератор переводит любую операцию `FLOAT_ROUND` в `x87_round(c, x)`, которая округляет по RC из `FPUControlWord`;
так `FIST`, `FISTP` и `FRNDINT` получают семантику настоящего x86 без особого случая.»

- [ ] **Step 7: Commit**

```bash
git add tools/recomp/emit.py tests/py/test_emit.py runtime/dispatch.h runtime/diag.h CMakeLists.txt docs/superpowers/specs/2026-11-29-recompiler-design.md
git commit -m "Generate C for all guest functions and the dispatch table"
```

---

### Task 7: Сверка семантики с Unicorn

**Files:**
- Create: `tests/py/test_unicorn_diff.py`, `tests/py/diffharness.py`, `tests/c/snippet_shim.c`

**Interfaces:**
- Consumes: `emit.generate_snippets`, `runtime/*` (core), `runtime/cpu_regs.c` (`cpu_get/cpu_set`).
- Produces: разделяемая библиотека `build/snip/libsnip.dylib` с функциями `snip_<name>(CPU*)`, `snip_mem_init()`,
  `snip_mem_base() -> uint8_t*`, `snip_cpu_new() -> CPU*`, `cpu_get/cpu_set/cpu_get_f/cpu_set_f`; Python-обвязка
  `diffharness.run_both(insn, regs:dict, mem:dict) -> (ours:dict, ref:dict)`.

Подход: для каждой мнемоники (кроме переходов, вызовов, `RET`, `INT`, `HLT`, строковых с `REP`, которые проверяются
отдельным тестом) берутся до 3 реальных инструкций из exe. Каждая исполняется как фрагмент из одной инструкции
`[a, a+n)` в Unicorn и в нашем C на одинаковом случайном состоянии. Регистры общего назначения указывают в
отображённую страницу `0x10000000–0x10100000`, чтобы операнды в памяти были валидны (у каждой инструкции два прогона:
«указатели» и «произвольные значения», второй — только если в её P-code нет LOAD/STORE).

- [ ] **Step 1: Обвязка C для библиотеки фрагментов**

`tests/c/snippet_shim.c`:
```c
#include <stdlib.h>
#include "recomp.h"
int g_check_returns = 0;
int g_trace_calls = 0;
void diag_enter(uint32_t fn) { (void)fn; }
void diag_leave(void) {}
void diag_ret_mismatch(CPU *c, uint32_t g, uint32_t e) { (void)c; (void)g; (void)e; }
void fatal(CPU *c, const char *fmt, ...) { (void)c; (void)fmt; abort(); }
int snip_mem_init(void) { return mem_init(); }
uint8_t *snip_mem_base(void) { return mem_base; }
CPU *snip_cpu_new(void) { return calloc(1, sizeof(CPU)); }
```

- [ ] **Step 2: Python-обвязка**

`tests/py/diffharness.py`:
```python
import ctypes
import json
import os
import random
import subprocess

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_ALL
from unicorn import x86_const as X

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
GPR = ["EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"]
FLAGS = {"CF": 0, "PF": 2, "ZF": 6, "SF": 7, "DF": 10, "OF": 11}   # AF не сравнивается
SCRATCH = 0x10000000
SKIP_MNEMONICS = {"CALL", "RET", "JMP", "INT", "INT3", "HLT", "IRET", "CPUID", "RDTSC", "IN", "OUT"}


def pick_insns(pcode_dir, per_mnemonic=3):
    picked, seen = [], {}
    for line in open(os.path.join(pcode_dir, "insns.jsonl")):
        ins = json.loads(line)
        m = ins["m"].split(".")[0]
        if m in SKIP_MNEMONICS or m.startswith("J") or m.startswith("LOOP") or m.startswith("REP"):
            continue
        if any(op[0] in ("BRANCH", "CBRANCH", "BRANCHIND", "CALL", "CALLIND", "RETURN", "CALLOTHER") for op in ins["ops"]):
            continue
        if any(v and v[0] == "register" and v[1] in (0x110, 0x114) for op in ins["ops"] for v in [op[1]] + op[2]):
            continue                                     # fs:/gs: — у Unicorn другая база сегмента
        if seen.get(m, 0) >= per_mnemonic:
            continue
        seen[m] = seen.get(m, 0) + 1
        picked.append(ins)
    return picked


def build_lib(pcode_dir, insns, exe_path):
    out = os.path.join(ROOT, "build", "snip")
    os.makedirs(out, exist_ok=True)
    lst = os.path.join(out, "list.txt")
    with open(lst, "w") as f:
        for ins in insns:
            f.write("%x %x i%x\n" % (ins["a"], ins["a"] + ins["n"], ins["a"]))
    csrc = os.path.join(out, "snippets.c")
    subprocess.check_call(["python3", "-m", "tools.recomp", "snippet", pcode_dir, lst, csrc], cwd=ROOT)
    lib = os.path.join(out, "libsnip.dylib")
    rt = [os.path.join(ROOT, "runtime", n) for n in ("mem.c", "x87.c", "userops.c", "cpu_regs.c")]
    subprocess.check_call(["clang", "-std=c11", "-O0", "-w", "-shared", "-fPIC", "-I", os.path.join(ROOT, "runtime"),
                           "-o", lib, csrc, os.path.join(ROOT, "tests", "c", "snippet_shim.c")] + rt)
    so = ctypes.CDLL(lib)
    so.snip_mem_init.restype = ctypes.c_int
    so.snip_mem_base.restype = ctypes.POINTER(ctypes.c_uint8)
    so.snip_cpu_new.restype = ctypes.c_void_p
    so.cpu_set.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint64]
    so.cpu_get.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint64)]
    assert so.snip_mem_init() == 0
    image = open(exe_path, "rb").read()
    return so, image


def load_image(write, image):
    """Секции PE в память по виртуальным адресам (без pefile — разбор заголовка вручную)."""
    import struct
    pe = struct.unpack_from("<I", image, 0x3c)[0]
    nsec = struct.unpack_from("<H", image, pe + 6)[0]
    opt = struct.unpack_from("<H", image, pe + 20)[0]
    sec = pe + 24 + opt
    for i in range(nsec):
        vsize, va, rsize, rptr = struct.unpack_from("<IIII", image, sec + i * 40 + 8)
        write(0x400000 + va, image[rptr:rptr + min(rsize, vsize)])


def random_state(rng, pointers):
    regs = {}
    for r in GPR:
        regs[r] = SCRATCH + 0x80000 + rng.randrange(-0x1000, 0x1000) if pointers else rng.getrandbits(32)
    regs["ESP"] = SCRATCH + 0x90000
    for f in FLAGS:
        regs[f] = rng.getrandbits(1)
    regs["DF"] = 0
    return regs


def run_unicorn(ins, regs, image, scratch):
    mu = Uc(UC_ARCH_X86, UC_MODE_32)
    mu.mem_map(0x400000, 0x300000, UC_PROT_ALL)
    mu.mem_map(SCRATCH, 0x100000, UC_PROT_ALL)
    load_image(mu.mem_write, image)
    mu.mem_write(SCRATCH, scratch)
    for r in GPR:
        mu.reg_write(getattr(X, "UC_X86_REG_" + r), regs[r])
    efl = 0x2
    for f, bit in FLAGS.items():
        efl |= regs[f] << bit
    mu.reg_write(X.UC_X86_REG_EFLAGS, efl)
    mu.emu_start(ins["a"], ins["a"] + ins["n"], count=1)
    out = {r: mu.reg_read(getattr(X, "UC_X86_REG_" + r)) for r in GPR}
    efl = mu.reg_read(X.UC_X86_REG_EFLAGS)
    for f, bit in FLAGS.items():
        out[f] = (efl >> bit) & 1
    out["mem"] = bytes(mu.mem_read(SCRATCH, 0x100000))
    return out


def run_ours(so, ins, regs, image, scratch, base_view):
    cpu = so.snip_cpu_new()
    load_image(lambda a, b: ctypes.memmove(ctypes.addressof(base_view.contents) + a, b, len(b)), image)
    ctypes.memmove(ctypes.addressof(base_view.contents) + SCRATCH, scratch, len(scratch))
    for name, v in regs.items():
        assert so.cpu_set(cpu, name.encode(), v) == 0, name
    getattr(so, "snip_i%x" % ins["a"])(ctypes.c_void_p(cpu))
    out = {}
    for name in list(GPR) + list(FLAGS):
        v = ctypes.c_uint64()
        so.cpu_get(cpu, name.encode(), ctypes.byref(v))
        out[name] = v.value
    out["mem"] = ctypes.string_at(ctypes.addressof(base_view.contents) + SCRATCH, 0x100000)
    return out


def flags_defined(mnemonic):
    """Флаги, которые инструкция оставляет неопределёнными по документации Intel, не сравниваются."""
    undefined = {
        "MUL": {"SF", "ZF", "PF"}, "IMUL": {"SF", "ZF", "PF"},
        "DIV": set(FLAGS), "IDIV": set(FLAGS),
        "SHL": {"OF"}, "SHR": {"OF"}, "SAR": {"OF"}, "ROL": {"OF"}, "ROR": {"OF"},
        "RCL": {"OF"}, "RCR": {"OF"}, "SHLD": {"OF"}, "SHRD": {"OF"},
        "AND": set(), "BSF": {"CF", "OF", "SF", "PF"}, "BSR": {"CF", "OF", "SF", "PF"},
    }
    return [f for f in FLAGS if f not in undefined.get(mnemonic.split(".")[0], set())]
```

- [ ] **Step 3: Тест сверки**

`tests/py/test_unicorn_diff.py`:
```python
import ctypes
import os
import random

import pytest

from diffharness import (GPR, SCRATCH, build_lib, flags_defined, pick_insns, random_state, run_ours, run_unicorn)


@pytest.fixture(scope="module")
def setup(request):
    pcode = request.getfixturevalue("pcode_dir")
    game = request.getfixturevalue("game_dir")
    insns = pick_insns(pcode)
    so, image = build_lib(pcode, insns, os.path.join(game, "tankEngl.exe"))
    return insns, so, image, so.snip_mem_base()


def compare(ins, so, image, base, seed, pointers):
    rng = random.Random(seed)
    regs = random_state(rng, pointers)
    scratch = rng.randbytes(0x100000) if seed % 4 == 0 else bytes(0x100000)
    ref = run_unicorn(ins, regs, image, scratch)
    ours = run_ours(so, ins, regs, image, scratch, base)
    diffs = []
    for r in GPR:
        if ref[r] != ours[r]:
            diffs.append("%s: ours=%08x ref=%08x" % (r, ours[r], ref[r]))
    for f in flags_defined(ins["m"]):
        if ref[f] != ours[f]:
            diffs.append("%s: ours=%d ref=%d" % (f, ours[f], ref[f]))
    if ref["mem"] != ours["mem"]:
        i = next(k for k in range(len(ref["mem"])) if ref["mem"][k] != ours["mem"][k])
        diffs.append("mem @%08x: ours=%02x ref=%02x" % (SCRATCH + i, ours["mem"][i], ref["mem"][i]))
    return diffs


def test_single_instructions_match_unicorn(setup):
    insns, so, image, base = setup
    failures = []
    for ins in insns:
        has_mem = any(op[0] in ("LOAD", "STORE") for op in ins["ops"])
        for seed in range(4):
            for pointers in ([True] if has_mem else [True, False]):
                d = compare(ins, so, image, base, seed * 7 + ins["a"], pointers)
                if d:
                    failures.append("0x%x %s seed=%d: %s" % (ins["a"], ins["m"], seed, "; ".join(d)))
                    break
    assert not failures, "\n".join(failures[:40]) + "\n(всего %d)" % len(failures)
```

- [ ] **Step 4: Прогнать и разобрать расхождения**

Run: `.venv/bin/pytest tests/py/test_unicorn_diff.py -x -q 2>&1 | tail -40`
Expected на первом прогоне: может быть FAIL со списком расхождений. Для каждого:
1. Расхождение в нашем переводе P-code — исправить `ops.py`/хелпер, добавить юнит-тест в `test_ops.py`.
2. Упрощение в SLEIGH (как у `FIST`) — особый случай в `ops.py` или в хелпере, комментарий со ссылкой на `ia.sinc`.
3. Неопределённый флаг по документации Intel, отсутствующий в `flags_defined` — добавить туда с комментарием.
Повторять, пока тест не пройдёт.

- [ ] **Step 5: Тест `__ftol` (0x448a80) с разными RC**

Добавить в `tests/py/test_unicorn_diff.py`:
```python
FTOL = 0x448a80


def test_ftol_truncates(setup, pcode_dir):
    """__ftol ставит RC=chop и делает FISTP: результат — отсечение, а не округление."""
    import json
    insns = []
    for line in open(os.path.join(pcode_dir, "insns.jsonl")):
        i = json.loads(line)
        if i["f"] == FTOL:
            insns.append(i)
    assert insns, "__ftol не найдена в выгрузке"
    _, so, image, base = setup
    # Проверка на нашей стороне: собрать всю функцию как фрагмент до RET и выполнить с ST0 = 2.75 и -2.75.
    # Ожидание: EAX = 2 и 0xfffffffe (-2).
    last = max(i["a"] for i in insns)
    lst = os.path.join(os.path.dirname(__file__), "..", "..", "build", "snip", "ftol.txt")
    open(lst, "w").write("%x %x ftol\n" % (FTOL, last))      # без финального RET
    import subprocess
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    csrc = os.path.join(root, "build", "snip", "ftol.c")
    subprocess.check_call(["python3", "-m", "tools.recomp", "snippet", pcode_dir, lst, csrc], cwd=root)
    lib = os.path.join(root, "build", "snip", "libftol.dylib")
    rt = [os.path.join(root, "runtime", n) for n in ("mem.c", "x87.c", "userops.c", "cpu_regs.c")]
    subprocess.check_call(["clang", "-std=c11", "-O0", "-w", "-shared", "-fPIC", "-I", os.path.join(root, "runtime"),
                           "-o", lib, csrc, os.path.join(root, "tests", "c", "snippet_shim.c")] + rt)
    f = ctypes.CDLL(lib)
    f.snip_mem_init()
    f.snip_cpu_new.restype = ctypes.c_void_p
    f.cpu_set.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint64]
    f.cpu_set_f.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_double]
    f.cpu_get.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint64)]
    for val, expected in ((2.75, 2), (-2.75, 0xfffffffe), (0.5, 0)):
        cpu = f.snip_cpu_new()
        f.cpu_set(cpu, b"ESP", 0x001ff000)
        f.cpu_set(cpu, b"EBP", 0x001ff100)
        f.cpu_set(cpu, b"FPUControlWord", 0x027f)            # RC=near, как при старте CRT
        f.cpu_set_f(cpu, b"ST0", val)
        f.snip_ftol(ctypes.c_void_p(cpu))
        eax = ctypes.c_uint64()
        f.cpu_get(cpu, b"EAX", ctypes.byref(eax))
        assert eax.value == expected, (val, hex(eax.value))
```

Run: `.venv/bin/pytest tests/py/test_unicorn_diff.py -v 2>&1 | tail -5`
Expected: оба теста passed. Если `test_ftol_truncates` падает с `EAX = 3` для 2.75 — `FLOAT_ROUND` не идёт через
`x87_round` или RC читается не из `FPUControlWord`; исправить.

- [ ] **Step 6: Commit**

```bash
git add tests/py/test_unicorn_diff.py tests/py/diffharness.py tests/c/snippet_shim.c tools/recomp/ops.py tests/py/test_ops.py runtime/x87.c runtime/x87.h
git commit -m "Add Unicorn differential tests for translated instructions"
```

---

### Task 8: Диспетчер, guest_call, диагностика, загрузчик PE

**Files:**
- Create: `runtime/dispatch.c`, `runtime/diag.c`, `runtime/loader.h`, `runtime/loader.c`, `win32/imports.h`, `win32/imports.c`,
  `tests/c/test_loader.c`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `g_guest_fns`/`g_guest_fn_count` (сгенерировано), `mem.h`.
- Produces:
  - `win32/imports.h`:
    ```c
    typedef uint32_t (*HostFn)(CPU *c);
    enum { STDCALL = 0, CDECL_ = 1 };
    typedef struct { const char *dll; const char *name; HostFn fn; uint8_t nargs; uint8_t conv; } ImportDef;
    #define ARG(n) MEM32(c->ESP + 4u + 4u * (uint32_t)(n))
    const ImportDef *import_find(const char *dll, const char *name);   /* без учёта регистра DLL */
    void imports_register(const ImportDef *defs, unsigned count);       /* вызывается модулями win32/dx/audio */
    ```
  - `runtime/dispatch.h` (дополнить): `uint32_t thunk_new(const char *label, HostFn fn, uint8_t nargs, uint8_t conv);`
    `uint32_t thunk_for_import(const char *dll, const char *name);` — трамплин для импорта (fn=NULL, если реализации нет).
    `void override_add(uint32_t addr, GuestFnPtr fn);`
  - `runtime/loader.h`: `int loader_load(CPU *c, const char *exe_path);` — проверка SHA-256, секции, IAT, TEB/PEB, стек,
    `FS_OFFSET`, `FPUControlWord = 0x027f`; `uint32_t loader_entry(void)` = `0x44ac70`;
    `uint32_t loader_find_resource_string(uint32_t id, char *buf, uint32_t max)` (для `LoadStringA`, задача 10).
  - `diag.c`: `fatal` (печать причины, EIP функции, регистров, теневого стека, последних 32 импортов; `abort()`),
    `diag_install_signal_handlers` (SIGSEGV/SIGBUS: перевод адреса через `mem_host_to_guest`).
  - Поведение `dispatch`: адрес ≥ `0xf0000000` → трамплин (`GUEST_RETURN` → фатально); иначе override, затем двоичный поиск
    в `g_guest_fns`; не найден → дописать адрес в `re/missing_entries.txt` и `fatal`.
  - Исполнение трамплина: `if (!fn) fatal("unimplemented: %s"); r = fn(c); c->EAX = r; c->ESP += 4 + (conv == STDCALL ? 4*nargs : 0);`
  - `guest_call`: как в спецификации (аргументы справа налево, `GUEST_RETURN`, `dispatch`, восстановление ESP для cdecl,
    проверка ESP для stdcall в отладке).

- [ ] **Step 1: Написать падающий тест загрузчика**

`tests/c/test_loader.c`:
```c
#include <string.h>
#include "recomp.h"
#include "loader.h"
#include "imports.h"
#include "test.h"

const char *g_game_dir = "", *g_cd_dir = "";
static uint32_t fake_GetVersion(CPU *c) { (void)c; return 0xC0000A04u; }
static const ImportDef defs[] = { {"KERNEL32.dll", "GetVersion", fake_GetVersion, 0, STDCALL} };

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: test_loader tankEngl.exe\n"); return 77; }
    imports_register(defs, 1);
    static CPU c;
    CHECK(mem_init() == 0);
    CHECK(loader_load(&c, argv[1]) == 0);
    CHECK_EQ(MEM16(0x400000), 0x5a4d);                     /* 'MZ' */
    CHECK_EQ(c.FS_OFFSET, 0x10000);
    CHECK_EQ(MEM32(0x10000 + 0x18), 0x10000);              /* TEB.Self */
    CHECK_EQ(MEM32(0x10000 + 0x00), 0xffffffff);           /* ExceptionList */
    CHECK_EQ(c.ESP, 0x001ffff0);
    CHECK_EQ(loader_entry(), 0x44ac70);
    uint32_t t = thunk_for_import("kernel32.dll", "GetVersion");
    CHECK(t >= 0xf0000010u);
    /* Вызов трамплина как из гостя: положить адрес возврата и выполнить. */
    c.ESP -= 4; WMEM32(c.ESP, 0x12345678);
    dispatch(&c, t);
    CHECK_EQ(c.EAX, 0xC0000A04u);
    CHECK_EQ(c.ESP, 0x001ffff0);
    TEST_MAIN_END;
}
```

- [ ] **Step 2: Реализовать imports.c**

`win32/imports.h`:
```c
#pragma once
#include <stdint.h>
#include "cpu_regs.h"
#include "mem.h"
typedef uint32_t (*HostFn)(CPU *c);
enum { STDCALL = 0, CDECL_ = 1 };
typedef struct { const char *dll; const char *name; HostFn fn; uint8_t nargs; uint8_t conv; } ImportDef;
#define ARG(n) MEM32(c->ESP + 4u + 4u * (uint32_t)(n))
const ImportDef *import_find(const char *dll, const char *name);
void imports_register(const ImportDef *defs, unsigned count);
extern const char *g_game_dir, *g_cd_dir;
```

`win32/imports.c`:
```c
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "imports.h"

static const ImportDef *table[2048];
static unsigned table_n;

void imports_register(const ImportDef *defs, unsigned count) {
    for (unsigned i = 0; i < count; i++) {
        if (table_n >= sizeof table / sizeof table[0]) abort();
        table[table_n++] = &defs[i];
    }
}

const ImportDef *import_find(const char *dll, const char *name) {
    for (unsigned i = 0; i < table_n; i++)
        if (!strcasecmp(table[i]->dll, dll) && !strcmp(table[i]->name, name)) return table[i];
    return NULL;
}
```

- [ ] **Step 3: Реализовать dispatch.c**

Дописать в `runtime/dispatch.h` перед концом:
```c
#include "imports.h"
uint32_t thunk_new(const char *label, HostFn fn, uint8_t nargs, uint8_t conv);
uint32_t thunk_for_import(const char *dll, const char *name);
void override_add(uint32_t addr, GuestFnPtr fn);
```
(`imports.h` включает только `cpu_regs.h` и `mem.h`, поэтому цикла включений нет.)

`runtime/dispatch.c`:
```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "recomp.h"
#include "imports.h"

typedef struct { char label[64]; HostFn fn; uint8_t nargs, conv; } Thunk;
static Thunk thunks[4096];
static unsigned thunk_n = 1;                 /* 0 зарезервирован под GUEST_RETURN */

typedef struct { uint32_t addr; GuestFnPtr fn; } Override;
static Override overrides[64];
static unsigned override_n;

uint32_t thunk_new(const char *label, HostFn fn, uint8_t nargs, uint8_t conv) {
    if (thunk_n >= sizeof thunks / sizeof thunks[0]) { fprintf(stderr, "too many thunks\n"); abort(); }
    Thunk *t = &thunks[thunk_n];
    snprintf(t->label, sizeof t->label, "%s", label);
    t->fn = fn; t->nargs = nargs; t->conv = conv;
    return GUEST_RETURN + 16u * thunk_n++;
}

uint32_t thunk_for_import(const char *dll, const char *name) {
    char label[64];
    snprintf(label, sizeof label, "%s!%s", dll, name);
    for (unsigned i = 1; i < thunk_n; i++)
        if (!strcasecmp(thunks[i].label, label)) return GUEST_RETURN + 16u * i;
    const ImportDef *d = import_find(dll, name);
    return thunk_new(label, d ? d->fn : NULL, d ? d->nargs : 0, d ? d->conv : STDCALL);
}

void override_add(uint32_t addr, GuestFnPtr fn) {
    overrides[override_n].addr = addr;
    overrides[override_n++].fn = fn;
}

static void run_thunk(CPU *c, uint32_t addr) {
    uint32_t i = (addr - GUEST_RETURN) / 16u;
    if (addr == GUEST_RETURN || i >= thunk_n || (addr & 15u)) fatal(c, "dispatch to bad thunk 0x%08x", addr);
    Thunk *t = &thunks[i];
    if (!t->fn) fatal(c, "unimplemented: %s", t->label);
    diag_note_import(t->label);
    uint32_t r = t->fn(c);
    c->EAX = r;
    c->ESP += 4u + (t->conv == STDCALL ? 4u * t->nargs : 0u);
}

void dispatch(CPU *c, uint32_t addr) {
    if (addr >= GUEST_RETURN) { run_thunk(c, addr); return; }
    for (unsigned i = 0; i < override_n; i++)
        if (overrides[i].addr == addr) { overrides[i].fn(c); return; }
    unsigned lo = 0, hi = g_guest_fn_count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (g_guest_fns[mid].addr < addr) lo = mid + 1; else hi = mid;
    }
    if (lo < g_guest_fn_count && g_guest_fns[lo].addr == addr) { g_guest_fns[lo].fn(c); return; }
    FILE *f = fopen("re/missing_entries.txt", "a");
    if (f) { fprintf(f, "0x%08x\n", addr); fclose(f); }
    fatal(c, "dispatch: no function at 0x%08x (added to re/missing_entries.txt)", addr);
}

uint32_t guest_call(CPU *c, uint32_t fn, int argc, const uint32_t *args, int cdecl) {
    uint32_t esp0 = c->ESP;
    for (int i = argc - 1; i >= 0; i--) { c->ESP -= 4; WMEM32(c->ESP, args[i]); }
    c->ESP -= 4; WMEM32(c->ESP, GUEST_RETURN);
    dispatch(c, fn);
    if (cdecl) c->ESP = esp0;
    else if (c->ESP != esp0) fatal(c, "guest_call 0x%08x: ESP 0x%08x != 0x%08x after stdcall", fn, c->ESP, esp0);
    return c->EAX;
}
```

Примечание: гость, вызванный через `guest_call`, сам делает `ret`/`ret N` — его P-code снимает `GUEST_RETURN` со стека,
C-функция возвращается, `RET_CHECK` сравнивает с `ra` (`GUEST_RETURN`), `dispatch` к `GUEST_RETURN` не происходит.

- [ ] **Step 4: Реализовать diag.c**

`runtime/diag.c`:
```c
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp.h"

int g_check_returns = 1;
int g_trace_calls = 0;
static uint32_t shadow[4096];
static int shadow_n;
static const char *recent_imports[32];
static unsigned recent_n;
static CPU *g_cpu;

void diag_enter(uint32_t fn) {
    if (shadow_n < 4096) shadow[shadow_n] = fn;
    shadow_n++;
    if (g_trace_calls) fprintf(stderr, "%*s> 0x%08x\n", shadow_n > 60 ? 60 : shadow_n, "", fn);
}
void diag_leave(void) { if (shadow_n > 0) shadow_n--; }
void diag_note_import(const char *name) { recent_imports[recent_n++ % 32] = name; }

static void dump(CPU *c) {
    if (c) fprintf(stderr, "EAX=%08x ECX=%08x EDX=%08x EBX=%08x ESP=%08x EBP=%08x ESI=%08x EDI=%08x\n",
                   c->EAX, c->ECX, c->EDX, c->EBX, c->ESP, c->EBP, c->ESI, c->EDI);
    fprintf(stderr, "guest call stack (innermost last):\n");
    int from = shadow_n > 24 ? shadow_n - 24 : 0;
    for (int i = from; i < shadow_n && i < 4096; i++) fprintf(stderr, "  0x%08x\n", shadow[i]);
    fprintf(stderr, "recent imports:\n");
    for (unsigned i = recent_n > 32 ? recent_n - 32 : 0; i < recent_n; i++) fprintf(stderr, "  %s\n", recent_imports[i % 32]);
}

void fatal(CPU *c, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "\nFATAL: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    dump(c ? c : g_cpu);
    abort();
}

void diag_ret_mismatch(CPU *c, uint32_t got, uint32_t expected) {
    fatal(c, "return address mismatch: popped 0x%08x, entry had 0x%08x", got, expected);
}

static void on_signal(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    uint32_t g = mem_host_to_guest(si->si_addr);
    signal(SIGABRT, SIG_DFL);
    fatal(g_cpu, "signal %d at host %p (guest 0x%08x)", sig, si->si_addr, g);
}

void diag_install_signal_handlers(CPU *c) {
    g_cpu = c;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_signal;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
}
```

- [ ] **Step 5: Реализовать загрузчик**

`runtime/loader.h`:
```c
#pragma once
#include <stdint.h>
#include "cpu_regs.h"
int loader_load(CPU *c, const char *exe_path);
uint32_t loader_entry(void);
uint32_t loader_find_resource_string(uint32_t id, char *buf, uint32_t max);
```

`runtime/loader.c`:
```c
#include <CommonCrypto/CommonDigest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp.h"
#include "loader.h"

static const char *EXE_SHA = "91420e7722daebd0adeb8d70aead274be577efc666f5c9a6d364848745679f87";
static uint32_t rsrc_rva;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

int loader_load(CPU *c, const char *exe_path) {
    FILE *f = fopen(exe_path, "rb");
    if (!f) { perror(exe_path); return -1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *img = malloc((size_t)n);
    if (fread(img, 1, (size_t)n, f) != (size_t)n) { fclose(f); return -1; }
    fclose(f);

    unsigned char dg[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(img, (CC_LONG)n, dg);
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", dg[i]);
    if (strcmp(hex, EXE_SHA)) { fprintf(stderr, "unsupported exe (sha256 %s)\n", hex); return -1; }

    uint32_t pe = rd32(img + 0x3c);
    uint16_t nsec = rd16(img + pe + 6), optsz = rd16(img + pe + 20);
    const uint8_t *opt = img + pe + 24;
    uint32_t hdrsz = rd32(opt + 60);
    mem_write_block(0x400000, img, hdrsz);
    const uint8_t *sec = opt + optsz;
    for (int i = 0; i < nsec; i++, sec += 40) {
        uint32_t vsize = rd32(sec + 8), va = rd32(sec + 12), rsize = rd32(sec + 16), rptr = rd32(sec + 20);
        mem_fill(0x400000 + va, 0, vsize);
        mem_write_block(0x400000 + va, img + rptr, rsize < vsize ? rsize : vsize);
    }
    rsrc_rva = rd32(opt + 96 + 2 * 8);                    /* DataDirectory[2] = resources */

    /* Импорты: DataDirectory[1]. */
    uint32_t imp = 0x400000 + rd32(opt + 96 + 1 * 8);
    for (;; imp += 20) {
        uint32_t ilt = MEM32(imp), name = MEM32(imp + 12), iat = MEM32(imp + 16);
        if (!name) break;
        char dll[64];
        mem_read_block(0x400000 + name, dll, sizeof dll - 1);
        dll[63] = 0;
        uint32_t look = 0x400000 + (ilt ? ilt : iat), slot = 0x400000 + iat;
        for (;; look += 4, slot += 4) {
            uint32_t e = MEM32(look);
            if (!e) break;
            char fname[128];
            if (e & 0x80000000u) snprintf(fname, sizeof fname, "#%u", e & 0xffff);
            else { mem_read_block(0x400000 + e + 2, fname, sizeof fname - 1); fname[127] = 0; }
            WMEM32(slot, thunk_for_import(dll, fname));
        }
    }
    free(img);

    /* TEB/PEB. */
    mem_fill(0x10000, 0, 0x2000);
    WMEM32(0x10000 + 0x00, 0xffffffffu);                 /* ExceptionList */
    WMEM32(0x10000 + 0x04, 0x00200000u);                 /* StackBase */
    WMEM32(0x10000 + 0x08, 0x00100000u);                 /* StackLimit */
    WMEM32(0x10000 + 0x18, 0x00010000u);                 /* Self */
    WMEM32(0x10000 + 0x20, 1u);                          /* ClientId.UniqueProcess */
    WMEM32(0x10000 + 0x24, 1u);                          /* ClientId.UniqueThread */
    WMEM32(0x10000 + 0x30, 0x00011000u);                 /* PEB */
    WMEM32(0x11000 + 0x08, 0x00400000u);                 /* PEB.ImageBaseAddress */

    memset(c, 0, sizeof *c);
    c->ESP = 0x001ffff0u;
    c->FS_OFFSET = 0x10000u;
    c->FPUControlWord = 0x027f;
    return 0;
}

uint32_t loader_entry(void) { return 0x0044ac70u; }

/* Строковые ресурсы: RT_STRING (6), блок = id/16 + 1, строка = id%16, язык — первый. */
static uint32_t rsrc_find(uint32_t dir, uint32_t id) {
    uint32_t base = 0x400000 + rsrc_rva;
    uint16_t named = MEM16(base + dir + 12), ids = MEM16(base + dir + 14);
    for (uint32_t i = 0; i < (uint32_t)named + ids; i++) {
        uint32_t ent = base + dir + 16 + 8 * i;
        if (id == 0xffffffffu || MEM32(ent) == id) return MEM32(ent + 4);
    }
    return 0;
}

uint32_t loader_find_resource_string(uint32_t id, char *buf, uint32_t max) {
    if (!rsrc_rva || !max) return 0;
    uint32_t t = rsrc_find(0, 6);
    if (!(t & 0x80000000u)) return 0;
    uint32_t b = rsrc_find(t & 0x7fffffffu, id / 16 + 1);
    if (!(b & 0x80000000u)) return 0;
    uint32_t l = rsrc_find(b & 0x7fffffffu, 0xffffffffu);
    if (!l || (l & 0x80000000u)) return 0;
    uint32_t data = 0x400000 + MEM32(0x400000 + rsrc_rva + l);
    uint32_t p = data;
    for (uint32_t k = 0; k < id % 16; k++) p += 2 + 2 * MEM16(p);
    uint32_t len = MEM16(p), i;
    for (i = 0; i < len && i + 1 < max; i++) buf[i] = (char)MEM16(p + 2 + 2 * i);  /* UTF-16 → cp1252 для ASCII */
    buf[i] = 0;
    return i;
}
```

- [ ] **Step 6: Цели CMake и прогон**

Добавить в `CMakeLists.txt`:
```cmake
add_library(rt STATIC runtime/dispatch.c runtime/diag.c runtime/loader.c win32/imports.c)
target_include_directories(rt PUBLIC runtime win32)
target_include_directories(gen PUBLIC win32)          # recomp.h → dispatch.h → imports.h
target_link_libraries(rt PUBLIC rt_core)

add_executable(test_loader tests/c/test_loader.c)
target_link_libraries(test_loader rt gen rt)
add_test(NAME loader COMMAND test_loader ${CMAKE_SOURCE_DIR}/original/game/tankEngl.exe)
```

Run: `cmake -S . -B build/cmake >/dev/null && cmake --build build/cmake -j --target test_loader 2>&1 | grep -E ' error' ; (cd build/cmake && ctest -R loader --output-on-failure)`
Expected: `loader` Passed.

- [ ] **Step 7: Commit**

```bash
git add runtime/dispatch.c runtime/dispatch.h runtime/diag.c runtime/loader.h runtime/loader.c win32/imports.h win32/imports.c tests/c/test_loader.c CMakeLists.txt
git commit -m "Add dispatcher, thunks, guest_call, diagnostics and PE loader"
```

---

### Task 9: Кучи гостя, импорты старта CRT и точка входа `tanktics`

**Files:**
- Create: `runtime/heap.h`, `runtime/heap.c`, `runtime/handles.h`, `runtime/handles.c`, `win32/kernel32.c`, `src/main.c`,
  `tests/c/test_heap.c`, `tests/boot/test_boot.sh`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces:
  - `heap.h`: `uint32_t heap_alloc(uint32_t size, int zero); void heap_free(uint32_t a); uint32_t heap_size(uint32_t a);
    uint32_t heap_realloc(uint32_t a, uint32_t size, int zero); uint32_t vm_alloc(uint32_t size);` (адреса из `0x10000000–0x3fffffff`,
    заголовок 16 байт перед блоком в гостевой памяти: `[0] size, [4] magic 0x48454150`).
  - `handles.h`: `uint32_t handle_new(int kind, void *obj); void *handle_get(uint32_t h, int kind); void handle_close(uint32_t h);`
    виды `H_FILE=1, H_HEAP=2, H_MUTEX=3, H_EVENT=4, H_MODULE=5, H_FIND=6`; значения `0x100 + 4*i`.
  - `kernel32.c`: `void kernel32_register(void);` и функция `uint32_t k32_last_error;` (для `GetLastError`/`SetLastError`),
    `void k32_set_cmdline(const char *s)`.
  - `src/main.c`: `tanktics --game DIR --cd DIR [--headless] [--script FILE] [--trace-imports] [--trace-calls] [--no-ret-check]`.
    До задачи 13 платформы нет: `main` только загружает exe и вызывает точку входа.
  - Глобальные пути: `const char *g_game_dir, *g_cd_dir;` в `src/main.c`, `extern` в `win32/imports.h`.
  - `--trace-imports`: `g_trace_imports` в `dispatch.c` — печать `label` при каждом вызове трамплина.

- [ ] **Step 1: Тест кучи**

`tests/c/test_heap.c`:
```c
#include "recomp.h"
#include "heap.h"
#include "test.h"

int main(void) {
    CHECK(mem_init() == 0);
    uint32_t a = heap_alloc(100, 1), b = heap_alloc(100, 0);
    CHECK(a >= 0x10000000u && a < 0x40000000u && (a & 7) == 0);
    CHECK(b != a);
    CHECK_EQ(heap_size(a), 100);
    CHECK_EQ(MEM32(a + 96), 0);
    WMEM32(a, 0xdeadbeef);
    uint32_t c2 = heap_realloc(a, 5000, 1);
    CHECK_EQ(MEM32(c2), 0xdeadbeef);
    CHECK_EQ(MEM32(c2 + 4996), 0);
    heap_free(b);
    uint32_t d = heap_alloc(90, 0);
    CHECK_EQ(d, b);                                   /* блок того же класса переиспользуется */
    uint32_t v = vm_alloc(0x10000);
    CHECK((v & 0xfff) == 0);
    TEST_MAIN_END;
}
```

- [ ] **Step 2: Реализовать heap.c и handles.c**

`runtime/heap.h`:
```c
#pragma once
#include <stdint.h>
uint32_t heap_alloc(uint32_t size, int zero);
void heap_free(uint32_t a);
uint32_t heap_size(uint32_t a);
uint32_t heap_realloc(uint32_t a, uint32_t size, int zero);
uint32_t vm_alloc(uint32_t size);
```

`runtime/heap.c`:
```c
#include <stdio.h>
#include <stdlib.h>
#include "recomp.h"
#include "heap.h"

#define MAGIC 0x48454150u
#define NCLASS 24
static uint32_t brk_ = 0x10000000u;
static uint32_t freelist[NCLASS];          /* гостевые адреса блоков; следующий — в первых 4 байтах блока */

static int klass(uint32_t size) { int k = 0; while ((16u << k) < size) k++; return k; }

static uint32_t bump(uint32_t n, uint32_t align) {
    uint32_t a = (brk_ + align - 1) & ~(align - 1);
    if ((uint64_t)a + n > 0x40000000u) { fprintf(stderr, "guest heap exhausted\n"); abort(); }
    brk_ = a + n;
    return a;
}

uint32_t heap_alloc(uint32_t size, int zero) {
    if (size == 0) size = 1;
    int k = klass(size);
    uint32_t blk;
    if (k < NCLASS && freelist[k]) { blk = freelist[k]; freelist[k] = MEM32(blk); }
    else blk = bump(16u + (k < NCLASS ? (16u << k) : size), 16) + 16u;
    WMEM32(blk - 16, size);
    WMEM32(blk - 12, MAGIC);
    WMEM32(blk - 8, (uint32_t)k);
    if (zero) mem_fill(blk, 0, size);
    return blk;
}

void heap_free(uint32_t a) {
    if (!a) return;
    if (MEM32(a - 12) != MAGIC) { fprintf(stderr, "heap_free: bad block 0x%08x\n", a); return; }
    int k = (int)MEM32(a - 8);
    WMEM32(a - 12, 0);
    if (k < NCLASS) { WMEM32(a, freelist[k]); freelist[k] = a; }
}

uint32_t heap_size(uint32_t a) { return MEM32(a - 12) == MAGIC ? MEM32(a - 16) : 0xffffffffu; }

uint32_t heap_realloc(uint32_t a, uint32_t size, int zero) {
    if (!a) return heap_alloc(size, zero);
    uint32_t old = heap_size(a), n = heap_alloc(size, zero);
    uint8_t tmp[4096];
    for (uint32_t off = 0; off < old && off < size; off += sizeof tmp) {
        uint32_t chunk = old - off < sizeof tmp ? old - off : (uint32_t)sizeof tmp;
        if (chunk > size - off) chunk = size - off;
        mem_read_block(a + off, tmp, chunk);
        mem_write_block(n + off, tmp, chunk);
    }
    heap_free(a);
    return n;
}

uint32_t vm_alloc(uint32_t size) {
    uint32_t a = bump((size + 0xfffu) & ~0xfffu, 0x1000);
    mem_fill(a, 0, size);
    return a;
}
```

`runtime/handles.h`:
```c
#pragma once
#include <stdint.h>
enum { H_FILE = 1, H_HEAP, H_MUTEX, H_EVENT, H_MODULE, H_FIND };
uint32_t handle_new(int kind, void *obj);
void *handle_get(uint32_t h, int kind);
int handle_kind(uint32_t h);
void handle_close(uint32_t h);
```

`runtime/handles.c`:
```c
#include <stddef.h>
#include "handles.h"
static struct { int kind; void *obj; } tab[1024];

uint32_t handle_new(int kind, void *obj) {
    for (unsigned i = 1; i < 1024; i++)
        if (!tab[i].kind) { tab[i].kind = kind; tab[i].obj = obj; return 0x100u + 4u * i; }
    return 0;
}
static int idx(uint32_t h) { return (h >= 0x104u && h < 0x100u + 4096u && !(h & 3)) ? (int)((h - 0x100u) / 4u) : -1; }
void *handle_get(uint32_t h, int kind) { int i = idx(h); return (i > 0 && tab[i].kind == kind) ? tab[i].obj : NULL; }
int handle_kind(uint32_t h) { int i = idx(h); return i > 0 ? tab[i].kind : 0; }
void handle_close(uint32_t h) { int i = idx(h); if (i > 0) { tab[i].kind = 0; tab[i].obj = NULL; } }
```

- [ ] **Step 3: kernel32 — импорты старта CRT**

`win32/kernel32.c` (контракт — таблица «Старт CRT» из спецификации):
```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "recomp.h"
#include "imports.h"
#include "heap.h"
#include "handles.h"

uint32_t k32_last_error;
static uint32_t cmdline_a, env_a, tls_used;
static const char *cmdline = "tankEngl.exe";

void k32_set_cmdline(const char *s) { cmdline = s; }

static uint32_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static uint32_t GetVersion_(CPU *c) { (void)c; return 0xC0000A04u; }
static uint32_t GetVersionExA_(CPU *c) {
    uint32_t p = ARG(0);
    WMEM32(p + 4, 4); WMEM32(p + 8, 10); WMEM32(p + 12, 0x040A08AEu); WMEM32(p + 16, 1);   /* Win98 4.10.2222 */
    WMEM8(p + 20, 0);
    return 1;
}
static uint32_t HeapCreate_(CPU *c) { (void)c; return handle_new(H_HEAP, NULL); }
static uint32_t HeapDestroy_(CPU *c) { handle_close(ARG(0)); return 1; }
static uint32_t HeapAlloc_(CPU *c) { return heap_alloc(ARG(2), ARG(1) & 8u); }       /* HEAP_ZERO_MEMORY = 8 */
static uint32_t HeapFree_(CPU *c) { heap_free(ARG(2)); return 1; }
static uint32_t HeapReAlloc_(CPU *c) { return heap_realloc(ARG(2), ARG(3), ARG(1) & 8u); }
static uint32_t HeapSize_(CPU *c) { return heap_size(ARG(2)); }
static uint32_t VirtualAlloc_(CPU *c) { return ARG(0) ? ARG(0) : vm_alloc(ARG(1)); }   /* MEM_COMMIT по уже выданному адресу — тот же адрес */
static uint32_t VirtualFree_(CPU *c) { (void)c; return 1; }
static uint32_t VirtualProtect_(CPU *c) { if (ARG(3)) WMEM32(ARG(3), 4); return 1; }  /* PAGE_READWRITE */
static uint32_t VirtualQuery_(CPU *c) {
    uint32_t a = ARG(0), m = ARG(1);
    mem_fill(m, 0, 28);
    WMEM32(m, a & ~0xfffu); WMEM32(m + 4, a & ~0xfffu); WMEM32(m + 8, 4); WMEM32(m + 12, 0x1000);
    WMEM32(m + 16, 0x1000); WMEM32(m + 20, 4); WMEM32(m + 24, 0x20000);
    return 28;
}
static uint32_t GlobalAlloc_(CPU *c) { return heap_alloc(ARG(1), ARG(0) & 0x40u); }  /* GMEM_ZEROINIT = 0x40 */
static uint32_t GlobalLock_(CPU *c) { return ARG(0); }
static uint32_t GlobalHandle_(CPU *c) { return ARG(0); }
static uint32_t GlobalFree_(CPU *c) { heap_free(ARG(0)); return 0; }
static uint32_t GlobalMemoryStatus_(CPU *c) {
    uint32_t p = ARG(0);
    WMEM32(p, 32); WMEM32(p + 4, 30); WMEM32(p + 8, 64u << 20); WMEM32(p + 12, 48u << 20);
    WMEM32(p + 16, 128u << 20); WMEM32(p + 20, 120u << 20); WMEM32(p + 24, 2047u << 20); WMEM32(p + 28, 2000u << 20);
    return 0;
}
static uint32_t TlsAlloc_(CPU *c) { (void)c; return tls_used < 64 ? tls_used++ : 0xffffffffu; }
static uint32_t TlsSetValue_(CPU *c) { if (ARG(0) >= 64) return 0; WMEM32(0x10000 + 0xe10 + 4 * ARG(0), ARG(1)); return 1; }
static uint32_t TlsGetValue_(CPU *c) { k32_last_error = 0; return ARG(0) < 64 ? MEM32(0x10000 + 0xe10 + 4 * ARG(0)) : 0; }
static uint32_t TlsFree_(CPU *c) { (void)c; return 1; }
static uint32_t Nop1_(CPU *c) { (void)c; return 1; }
static uint32_t Nop0_(CPU *c) { (void)c; return 0; }
static uint32_t InterlockedIncrement_(CPU *c) { uint32_t v = MEM32(ARG(0)) + 1; WMEM32(ARG(0), v); return v; }
static uint32_t InterlockedDecrement_(CPU *c) { uint32_t v = MEM32(ARG(0)) - 1; WMEM32(ARG(0), v); return v; }
static uint32_t GetStartupInfoA_(CPU *c) { mem_fill(ARG(0), 0, 68); WMEM32(ARG(0), 68); return 0; }
static uint32_t GetCommandLineA_(CPU *c) { (void)c; if (!cmdline_a) cmdline_a = hostobj_strdup(cmdline); return cmdline_a; }
static uint32_t GetEnvironmentStrings_(CPU *c) { (void)c; if (!env_a) env_a = hostobj_alloc(4); return env_a; }
static uint32_t GetACP_(CPU *c) { (void)c; return 1252; }
static uint32_t GetOEMCP_(CPU *c) { (void)c; return 437; }
static uint32_t GetCPInfo_(CPU *c) {
    uint32_t p = ARG(1);
    mem_fill(p, 0, 20); WMEM32(p, 1); WMEM8(p + 4, '?');
    return 1;
}
static uint32_t GetStdHandle_(CPU *c) { (void)c; return 0xffffffffu; }
static uint32_t GetFileType_(CPU *c) { return handle_kind(ARG(0)) == H_FILE ? 1u : 0u; }
static uint32_t GetModuleHandleA_(CPU *c) {
    if (!ARG(0)) return 0x400000u;
    char n[64]; mem_read_block(ARG(0), n, 63); n[63] = 0;
    extern uint32_t k32_module_by_name(const char *);
    return k32_module_by_name(n);
}
static uint32_t GetModuleFileNameA_(CPU *c) {
    const char *p = "C:\\TANKTICS\\tankEngl.exe";
    uint32_t n = (uint32_t)strlen(p) + 1;
    if (n > ARG(2)) n = ARG(2);
    mem_write_block(ARG(1), p, n);
    return n - 1;
}
static uint32_t GetLastError_(CPU *c) { (void)c; return k32_last_error; }
static uint32_t SetLastError_(CPU *c) { k32_last_error = ARG(0); return 0; }
static uint32_t ExitProcess_(CPU *c) { fprintf(stderr, "ExitProcess(%u)\n", ARG(0)); exit((int)ARG(0)); }
static uint32_t TerminateProcess_(CPU *c) { fprintf(stderr, "TerminateProcess(%u)\n", ARG(1)); exit((int)ARG(1)); }
static uint32_t FatalAppExitA_(CPU *c) { char m[256]; mem_read_block(ARG(1), m, 255); m[255] = 0; fatal(c, "FatalAppExit: %s", m); }
static uint32_t GetTickCount_(CPU *c) { (void)c; return now_ms(); }
static uint32_t GetCurrentProcess_(CPU *c) { (void)c; return 0xffffffffu; }
static uint32_t GetCurrentThread_(CPU *c) { (void)c; return 0xfffffffeu; }
static uint32_t GetCurrentId_(CPU *c) { (void)c; return 1; }
static uint32_t OutputDebugStringA_(CPU *c) { char m[512]; uint32_t n = mem_strlen(ARG(0)); if (n > 511) n = 511; mem_read_block(ARG(0), m, n); m[n] = 0; fprintf(stderr, "[guest] %s", m); return 0; }
static uint32_t IsBadPtr_(CPU *c) { (void)c; return 0; }
static uint32_t GetSystemInfo_(CPU *c) {
    uint32_t p = ARG(0);
    mem_fill(p, 0, 36); WMEM32(p + 4, 0x1000); WMEM32(p + 8, 0x10000); WMEM32(p + 12, 0x7ffeffff);
    WMEM32(p + 16, 1); WMEM32(p + 20, 1); WMEM32(p + 24, 586); WMEM32(p + 28, 0x10000);
    return 0;
}
static uint32_t GetLocalTime_(CPU *c) {
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    uint32_t p = ARG(0);
    WMEM16(p, (uint16_t)(tm.tm_year + 1900)); WMEM16(p + 2, (uint16_t)(tm.tm_mon + 1)); WMEM16(p + 4, (uint16_t)tm.tm_wday);
    WMEM16(p + 6, (uint16_t)tm.tm_mday); WMEM16(p + 8, (uint16_t)tm.tm_hour); WMEM16(p + 10, (uint16_t)tm.tm_min);
    WMEM16(p + 12, (uint16_t)tm.tm_sec); WMEM16(p + 14, 0);
    return 0;
}
static uint32_t GetTimeZoneInformation_(CPU *c) { mem_fill(ARG(0), 0, 172); return 0; }   /* TIME_ZONE_ID_UNKNOWN */
static uint32_t GetLocaleInfoA_(CPU *c) {
    /* LOCALE_IDEFAULTANSICODEPAGE (0x1004) → "1252", иначе пустая строка. */
    const char *v = (ARG(1) & 0xffff) == 0x1004 ? "1252" : "";
    uint32_t n = (uint32_t)strlen(v) + 1;
    if (!ARG(3)) return n;
    if (n > ARG(3)) n = ARG(3);
    mem_write_block(ARG(2), v, n);
    return n;
}
static uint32_t MultiByteToWideChar_(CPU *c) {
    uint32_t src = ARG(2), dst = ARG(4), cap = ARG(5);
    int32_t len = (int32_t)ARG(3);
    uint32_t n = len < 0 ? mem_strlen(src) + 1 : (uint32_t)len;
    if (!cap) return n;
    for (uint32_t i = 0; i < n && i < cap; i++) WMEM16(dst + 2 * i, MEM8(src + i));
    return n < cap ? n : cap;
}
static uint32_t WideCharToMultiByte_(CPU *c) {
    uint32_t src = ARG(2), dst = ARG(4), cap = ARG(5);
    int32_t len = (int32_t)ARG(3);
    uint32_t n = 0;
    if (len < 0) { while (MEM16(src + 2 * n)) n++; n++; } else n = (uint32_t)len;
    if (!cap) return n;
    for (uint32_t i = 0; i < n && i < cap; i++) { uint16_t w = MEM16(src + 2 * i); WMEM8(dst + i, (uint8_t)(w < 256 ? w : '?')); }
    return n < cap ? n : cap;
}
static uint32_t GetStringTypeA_(CPU *c) {     /* (lcid, type, src, len, out) */
    uint32_t src = ARG(2), out = ARG(4);
    int32_t len = (int32_t)ARG(3);
    uint32_t n = len < 0 ? mem_strlen(src) + 1 : (uint32_t)len;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t ch = MEM8(src + i);
        uint16_t t = 0;
        if (ch >= '0' && ch <= '9') t |= 0x4 | 0x80;                  /* C1_DIGIT | C1_XDIGIT */
        if ((ch | 32) >= 'a' && (ch | 32) <= 'z') t |= 0x100 | (ch < 'a' ? 0x1 : 0x2) | (((ch | 32) <= 'f') ? 0x80 : 0);
        if (ch == ' ' || (ch >= 9 && ch <= 13)) t |= 0x8 | (ch == ' ' ? 0x40 : 0);
        if (ch < 32 || ch == 127) t |= 0x20;
        if (ch > 32 && ch < 127 && !(t & 0x104)) t |= 0x10;            /* C1_PUNCT */
        WMEM16(out + 2 * i, t);
    }
    return 1;
}
static uint32_t GetStringTypeW_(CPU *c) {     /* (type, src, len, out) */
    uint32_t src = ARG(1), out = ARG(3);
    int32_t len = (int32_t)ARG(2);
    uint32_t n = 0;
    if (len < 0) { while (MEM16(src + 2 * n)) n++; n++; } else n = (uint32_t)len;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t ch = MEM16(src + 2 * i), t = 0;
        if (ch >= '0' && ch <= '9') t |= 0x84;
        if ((ch | 32) >= 'a' && (ch | 32) <= 'z') t |= 0x100 | (ch < 'a' ? 0x1 : 0x2);
        if (ch == ' ' || (ch >= 9 && ch <= 13)) t |= 0x8;
        if (ch < 32) t |= 0x20;
        WMEM16(out + 2 * i, t);
    }
    return 1;
}
static uint32_t LCMapStringA_(CPU *c) {       /* (lcid, flags, src, srclen, dst, dstlen) */
    uint32_t flags = ARG(1), src = ARG(2), dst = ARG(4), cap = ARG(5);
    int32_t len = (int32_t)ARG(3);
    uint32_t n = len < 0 ? mem_strlen(src) + 1 : (uint32_t)len;
    if (!cap) return n;
    for (uint32_t i = 0; i < n && i < cap; i++) {
        uint8_t ch = MEM8(src + i);
        if ((flags & 0x100) && ch >= 'A' && ch <= 'Z') ch += 32;      /* LCMAP_LOWERCASE */
        if ((flags & 0x200) && ch >= 'a' && ch <= 'z') ch -= 32;      /* LCMAP_UPPERCASE */
        WMEM8(dst + i, ch);
    }
    return n;
}
static uint32_t CompareStringA_(CPU *c) {     /* (lcid, flags, s1, n1, s2, n2) → 1/2/3 */
    uint32_t s1 = ARG(2), s2 = ARG(4);
    int32_t n1 = (int32_t)ARG(3), n2 = (int32_t)ARG(5);
    uint32_t l1 = n1 < 0 ? mem_strlen(s1) : (uint32_t)n1, l2 = n2 < 0 ? mem_strlen(s2) : (uint32_t)n2;
    for (uint32_t i = 0; i < l1 && i < l2; i++) {
        uint8_t a = MEM8(s1 + i), b = MEM8(s2 + i);
        if (ARG(1) & 1) { if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; }
        if (a != b) return a < b ? 1 : 3;
    }
    return l1 == l2 ? 2 : (l1 < l2 ? 1 : 3);
}
static uint32_t lstrcpyA_(CPU *c) { uint32_t n = mem_strlen(ARG(1)) + 1; char *t = malloc(n); mem_read_block(ARG(1), t, n); mem_write_block(ARG(0), t, n); free(t); return ARG(0); }
static uint32_t lstrcatA_(CPU *c) { uint32_t d = ARG(0) + mem_strlen(ARG(0)); uint32_t n = mem_strlen(ARG(1)) + 1; char *t = malloc(n); mem_read_block(ARG(1), t, n); mem_write_block(d, t, n); free(t); return ARG(0); }
static uint32_t RaiseException_(CPU *c) { fatal(c, "RaiseException(0x%08x)", ARG(0)); }
static uint32_t RtlUnwind_(CPU *c) { fatal(c, "RtlUnwind called"); }
static uint32_t FormatMessageA_(CPU *c) { if (ARG(4) && ARG(5)) WMEM8(ARG(4), 0); return 0; }
static uint32_t LocalFree_(CPU *c) { heap_free(ARG(0)); return 0; }
static uint32_t CreateMutexA_(CPU *c) { (void)c; k32_last_error = 0; return handle_new(H_MUTEX, NULL); }
static uint32_t WaitForSingleObject_(CPU *c) { (void)c; return 0; }       /* WAIT_OBJECT_0 */
static uint32_t CloseHandleMutex_(CPU *c) { handle_close(ARG(0)); return 1; }
static uint32_t SetEnvironmentVariableA_(CPU *c) { (void)c; return 1; }
static uint32_t CreateProcessA_(CPU *c) { (void)c; k32_last_error = 2; return 0; }
static uint32_t Sleep_(CPU *c) { struct timespec ts = { ARG(0) / 1000, (long)(ARG(0) % 1000) * 1000000L }; nanosleep(&ts, NULL); return 0; }

/* Фиктивные HMODULE для DLL, которые гость грузит динамически. Адреса вне отображённой памяти:
   гость использует их только как ключи для GetProcAddress. */
static const char *k32_mods[] = { "KERNEL32", "USER32", "DDRAW", "DINPUT", "DMUSIC", "GDI32", "WINMM" };

uint32_t k32_module_by_name(const char *n) {
    char base[64];
    size_t k = 0;
    for (; n[k] && n[k] != '.' && k < sizeof base - 1; k++) base[k] = n[k];
    base[k] = 0;
    for (unsigned i = 0; i < sizeof k32_mods / sizeof k32_mods[0]; i++)
        if (!strcasecmp(base, k32_mods[i])) return 0x0fff0000u - 0x10000u * i;
    return 0;
}

static const ImportDef defs[] = {
    {"KERNEL32.dll", "GetVersion", GetVersion_, 0, STDCALL},
    {"KERNEL32.dll", "GetVersionExA", GetVersionExA_, 1, STDCALL},
    {"KERNEL32.dll", "HeapCreate", HeapCreate_, 3, STDCALL},
    {"KERNEL32.dll", "HeapDestroy", HeapDestroy_, 1, STDCALL},
    {"KERNEL32.dll", "HeapAlloc", HeapAlloc_, 3, STDCALL},
    {"KERNEL32.dll", "HeapFree", HeapFree_, 3, STDCALL},
    {"KERNEL32.dll", "HeapReAlloc", HeapReAlloc_, 4, STDCALL},
    {"KERNEL32.dll", "HeapSize", HeapSize_, 3, STDCALL},
    {"KERNEL32.dll", "VirtualAlloc", VirtualAlloc_, 4, STDCALL},
    {"KERNEL32.dll", "VirtualFree", VirtualFree_, 3, STDCALL},
    {"KERNEL32.dll", "VirtualProtect", VirtualProtect_, 4, STDCALL},
    {"KERNEL32.dll", "VirtualQuery", VirtualQuery_, 3, STDCALL},
    {"KERNEL32.dll", "GlobalAlloc", GlobalAlloc_, 2, STDCALL},
    {"KERNEL32.dll", "GlobalLock", GlobalLock_, 1, STDCALL},
    {"KERNEL32.dll", "GlobalHandle", GlobalHandle_, 1, STDCALL},
    {"KERNEL32.dll", "GlobalFree", GlobalFree_, 1, STDCALL},
    {"KERNEL32.dll", "GlobalMemoryStatus", GlobalMemoryStatus_, 1, STDCALL},
    {"KERNEL32.dll", "TlsAlloc", TlsAlloc_, 0, STDCALL},
    {"KERNEL32.dll", "TlsSetValue", TlsSetValue_, 2, STDCALL},
    {"KERNEL32.dll", "TlsGetValue", TlsGetValue_, 1, STDCALL},
    {"KERNEL32.dll", "TlsFree", TlsFree_, 1, STDCALL},
    {"KERNEL32.dll", "InitializeCriticalSection", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "EnterCriticalSection", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "LeaveCriticalSection", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "DeleteCriticalSection", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "InterlockedIncrement", InterlockedIncrement_, 1, STDCALL},
    {"KERNEL32.dll", "InterlockedDecrement", InterlockedDecrement_, 1, STDCALL},
    {"KERNEL32.dll", "GetStartupInfoA", GetStartupInfoA_, 1, STDCALL},
    {"KERNEL32.dll", "GetCommandLineA", GetCommandLineA_, 0, STDCALL},
    {"KERNEL32.dll", "GetEnvironmentStrings", GetEnvironmentStrings_, 0, STDCALL},
    {"KERNEL32.dll", "GetEnvironmentStringsW", Nop0_, 0, STDCALL},
    {"KERNEL32.dll", "FreeEnvironmentStringsA", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "FreeEnvironmentStringsW", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "GetACP", GetACP_, 0, STDCALL},
    {"KERNEL32.dll", "GetOEMCP", GetOEMCP_, 0, STDCALL},
    {"KERNEL32.dll", "GetCPInfo", GetCPInfo_, 2, STDCALL},
    {"KERNEL32.dll", "GetStdHandle", GetStdHandle_, 1, STDCALL},
    {"KERNEL32.dll", "GetFileType", GetFileType_, 1, STDCALL},
    {"KERNEL32.dll", "SetHandleCount", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "SetStdHandle", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "GetModuleHandleA", GetModuleHandleA_, 1, STDCALL},
    {"KERNEL32.dll", "GetModuleFileNameA", GetModuleFileNameA_, 3, STDCALL},
    {"KERNEL32.dll", "GetLastError", GetLastError_, 0, STDCALL},
    {"KERNEL32.dll", "SetLastError", SetLastError_, 1, STDCALL},
    {"KERNEL32.dll", "ExitProcess", ExitProcess_, 1, STDCALL},
    {"KERNEL32.dll", "TerminateProcess", TerminateProcess_, 2, STDCALL},
    {"KERNEL32.dll", "FatalAppExitA", FatalAppExitA_, 2, STDCALL},
    {"KERNEL32.dll", "SetUnhandledExceptionFilter", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "UnhandledExceptionFilter", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "SetConsoleCtrlHandler", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "SetPriorityClass", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "GetTickCount", GetTickCount_, 0, STDCALL},
    {"KERNEL32.dll", "GetCurrentProcess", GetCurrentProcess_, 0, STDCALL},
    {"KERNEL32.dll", "GetCurrentThread", GetCurrentThread_, 0, STDCALL},
    {"KERNEL32.dll", "GetCurrentThreadId", GetCurrentId_, 0, STDCALL},
    {"KERNEL32.dll", "GetCurrentProcessId", GetCurrentId_, 0, STDCALL},
    {"KERNEL32.dll", "OutputDebugStringA", OutputDebugStringA_, 1, STDCALL},
    {"KERNEL32.dll", "IsBadReadPtr", IsBadPtr_, 2, STDCALL},
    {"KERNEL32.dll", "IsBadWritePtr", IsBadPtr_, 2, STDCALL},
    {"KERNEL32.dll", "IsBadCodePtr", IsBadPtr_, 1, STDCALL},
    {"KERNEL32.dll", "GetSystemInfo", GetSystemInfo_, 1, STDCALL},
    {"KERNEL32.dll", "GetLocalTime", GetLocalTime_, 1, STDCALL},
    {"KERNEL32.dll", "GetTimeZoneInformation", GetTimeZoneInformation_, 1, STDCALL},
    {"KERNEL32.dll", "GetLocaleInfoA", GetLocaleInfoA_, 4, STDCALL},
    {"KERNEL32.dll", "GetLocaleInfoW", Nop0_, 4, STDCALL},
    {"KERNEL32.dll", "GetUserDefaultLCID", GetACP_, 0, STDCALL},
    {"KERNEL32.dll", "IsValidLocale", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "IsValidCodePage", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "EnumSystemLocalesA", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "MultiByteToWideChar", MultiByteToWideChar_, 6, STDCALL},
    {"KERNEL32.dll", "WideCharToMultiByte", WideCharToMultiByte_, 8, STDCALL},
    {"KERNEL32.dll", "GetStringTypeA", GetStringTypeA_, 5, STDCALL},
    {"KERNEL32.dll", "GetStringTypeW", GetStringTypeW_, 4, STDCALL},
    {"KERNEL32.dll", "LCMapStringA", LCMapStringA_, 6, STDCALL},
    {"KERNEL32.dll", "LCMapStringW", Nop0_, 6, STDCALL},
    {"KERNEL32.dll", "CompareStringA", CompareStringA_, 6, STDCALL},
    {"KERNEL32.dll", "CompareStringW", Nop0_, 6, STDCALL},
    {"KERNEL32.dll", "lstrcpyA", lstrcpyA_, 2, STDCALL},
    {"KERNEL32.dll", "lstrcatA", lstrcatA_, 2, STDCALL},
    {"KERNEL32.dll", "RaiseException", RaiseException_, 4, STDCALL},
    {"KERNEL32.dll", "RtlUnwind", RtlUnwind_, 4, STDCALL},
    {"KERNEL32.dll", "FormatMessageA", FormatMessageA_, 7, STDCALL},
    {"KERNEL32.dll", "LocalFree", LocalFree_, 1, STDCALL},
    {"KERNEL32.dll", "CreateMutexA", CreateMutexA_, 3, STDCALL},
    {"KERNEL32.dll", "ReleaseMutex", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "WaitForSingleObject", WaitForSingleObject_, 2, STDCALL},
    {"KERNEL32.dll", "SetEnvironmentVariableA", SetEnvironmentVariableA_, 2, STDCALL},
    {"KERNEL32.dll", "CreateProcessA", CreateProcessA_, 10, STDCALL},
    {"KERNEL32.dll", "Sleep", Sleep_, 1, STDCALL},
};

void kernel32_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }
```

`CloseHandle` для мьютексов и файлов реализуется в `win32/files.c` (задача 12) через `handle_kind`; до тех пор в
`kernel32.c` добавить временную запись `{"KERNEL32.dll", "CloseHandle", CloseHandleMutex_, 1, STDCALL}` и удалить её в задаче 12.

- [ ] **Step 4: main.c**

`src/main.c`:
```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp.h"
#include "loader.h"
#include "imports.h"

const char *g_game_dir = "original/game";
const char *g_cd_dir = "original/cd";
const char *g_script = NULL;
int g_headless = 0;
extern int g_trace_imports;

void kernel32_register(void);
void modules_register_all(void);   /* в задачах 10–13 сюда добавляются user32, misc, files, dx, audio, platform */

static CPU cpu;

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--game") && i + 1 < argc) g_game_dir = argv[++i];
        else if (!strcmp(argv[i], "--cd") && i + 1 < argc) g_cd_dir = argv[++i];
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) g_script = argv[++i];
        else if (!strcmp(argv[i], "--headless")) g_headless = 1;
        else if (!strcmp(argv[i], "--trace-imports")) g_trace_imports = 1;
        else if (!strcmp(argv[i], "--trace-calls")) g_trace_calls = 1;
        else if (!strcmp(argv[i], "--no-ret-check")) g_check_returns = 0;
        else { fprintf(stderr, "unknown argument %s\n", argv[i]); return 2; }
    }
    if (mem_init()) return 1;                 /* до регистрации: COM-таблицы методов живут в памяти гостя */
    kernel32_register();
    modules_register_all();
    char exe[1024];
    snprintf(exe, sizeof exe, "%s/tankEngl.exe", g_game_dir);
    if (loader_load(&cpu, exe)) return 1;
    diag_install_signal_handlers(&cpu);
    guest_call(&cpu, loader_entry(), 0, NULL, 1);
    fprintf(stderr, "entry returned EAX=%u\n", cpu.EAX);
    return (int)cpu.EAX;
}
```

`src/modules.c`:
```c
void modules_register_all(void) {}
```

В `runtime/dispatch.c` добавить `int g_trace_imports;` и в `run_thunk` после `diag_note_import`:
`if (g_trace_imports) fprintf(stderr, "[imp] %s\n", t->label);`

- [ ] **Step 5: Цели CMake и тест загрузки до первого недостающего импорта**

Добавить в `CMakeLists.txt`:
```cmake
target_sources(rt PRIVATE runtime/heap.c runtime/handles.c win32/kernel32.c)
add_executable(test_heap tests/c/test_heap.c)
target_link_libraries(test_heap rt gen rt)
add_test(NAME heap COMMAND test_heap)

add_executable(tanktics src/main.c src/modules.c)
target_link_libraries(tanktics rt gen rt)
```

`tests/boot/test_boot.sh`:
```sh
#!/bin/sh
# Загрузка доходит дальше старта CRT: первый нереализованный импорт — не из списка старта.
set -u
BIN=${1:-build/cmake/tanktics}
OUT=$("$BIN" --game original/game --cd original/cd --headless 2>&1)
echo "$OUT" | tail -30
echo "$OUT" | grep -q "unimplemented: KERNEL32" && { echo "FAIL: kernel32 import missing"; exit 1; }
echo "$OUT" | grep -qE "unimplemented: (USER32|ole32|DDRAW|GDI32|WINMM|ADVAPI32)" && { echo "PASS: CRT start done"; exit 0; }
echo "FAIL: unexpected stop"; exit 1
```

Run:
```bash
cmake -S . -B build/cmake >/dev/null && cmake --build build/cmake -j 2>&1 | grep -E ' error' ; (cd build/cmake && ctest -R heap --output-on-failure)
chmod +x tests/boot/test_boot.sh && tests/boot/test_boot.sh
```
Expected: `heap` Passed; `PASS: CRT start done` (обычно первым падает `unimplemented: ole32!CoInitialize` или
`USER32!FindWindowA`). Если падает раньше:
- `dispatch: no function at …` — перезапустить `tools/export.sh` (адрес уже в `re/missing_entries.txt`), затем `gen` и сборку;
- `return address mismatch` / сигнал — разобрать по теневому стеку и `--trace-imports`, исправить в генераторе или импорте,
  добавить регрессионный тест (pytest в `test_ops.py`/`test_emit.py` или C-тест);
- `unimplemented: KERNEL32!X` — добавить X в `kernel32.c` по документации Win32.

- [ ] **Step 6: Commit**

```bash
git add runtime/heap.h runtime/heap.c runtime/handles.h runtime/handles.c win32/kernel32.c src/main.c src/modules.c tests/c/test_heap.c tests/boot/test_boot.sh runtime/dispatch.c CMakeLists.txt
git commit -m "Run guest CRT startup with kernel32 imports"
```

---

### Task 10: user32, gdi32, advapi32, winmm, ole32: окно, сообщения, таймеры

**Files:**
- Create: `win32/user32.c`, `win32/misc.c`, `win32/msgq.h`, `win32/msgq.c`, `platform/platform.h`, `platform/null.c`, `tests/c/test_msgq.c`
- Modify: `src/modules.c`, `CMakeLists.txt`

**Interfaces:**
- Produces:
  - `platform/platform.h`:
    ```c
    #pragma once
    #include <stdint.h>
    int  plat_init(int headless);
    void plat_pump(void);                         /* события → msgq_post(...), состояние ввода */
    void plat_wait(uint32_t timeout_ms);          /* ждать событие или таймаут */
    uint32_t plat_ticks(void);
    void plat_mouse(int32_t *x, int32_t *y, uint32_t *buttons);   /* 0..639, 0..479; бит0 — левая, бит1 — правая */
    void plat_warp_mouse(int32_t x, int32_t y);
    const uint8_t *plat_keys(void);               /* 256 байт, индекс — DIK-скан-код; 0x80 = нажата */
    void plat_present8(const uint8_t *pix, int pitch, int w, int h, const uint8_t *pal_rgbx);
    void plat_present16(const uint16_t *pix, int pitch, int w, int h);
    void plat_frame_done(void);                   /* счётчик кадров для скрипта */
    ```
    `platform/null.c` — реализация без окна для задач 10–12 (часы реальные, ввода нет, present ничего не делает).
  - `win32/msgq.h`: `void msgq_post(uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp); int msgq_peek(uint32_t out_msg_guest, int remove);
    void timers_run(CPU *c); uint32_t g_hwnd_wndproc; uint32_t g_main_hwnd;`
  - `GUEST_HWND` = `0x00010100` (фиктивное значение, не указатель хоста).

- [ ] **Step 1: Тест очереди сообщений с `PM_NOREMOVE`**

`tests/c/test_msgq.c`:
```c
#include "recomp.h"
#include "msgq.h"
#include "test.h"

int main(void) {
    CHECK(mem_init() == 0);
    msgq_post(0x10100, 0x200, 0, (10u << 16) | 20u);          /* WM_MOUSEMOVE */
    CHECK(msgq_peek(0x10000000, 0) == 1);                     /* PM_NOREMOVE */
    CHECK_EQ(MEM32(0x10000004), 0x200);
    CHECK(msgq_peek(0x10000000, 1) == 1);                     /* PM_REMOVE */
    CHECK(msgq_peek(0x10000000, 1) == 0);
    TEST_MAIN_END;
}
```

- [ ] **Step 2: Реализовать msgq.c и null.c**

`win32/msgq.h`:
```c
#pragma once
#include <stdint.h>
#include "cpu_regs.h"
#define GUEST_HWND 0x00010100u
void msgq_post(uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp);
int msgq_peek(uint32_t msg_guest, int remove);
int msgq_empty(void);
uint32_t timer_add(uint32_t delay, uint32_t cb, uint32_t user, int periodic);
void timer_kill(uint32_t id);
void timers_run(CPU *c);
uint32_t timers_next_due_ms(void);
```

`win32/msgq.c`:
```c
#include <string.h>
#include "recomp.h"
#include "msgq.h"
#include "platform.h"

typedef struct { uint32_t hwnd, msg, wp, lp, time; } Msg;
static Msg q[256];
static unsigned qh, qt;

void msgq_post(uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp) {
    if (qt - qh >= 256) return;
    q[qt++ % 256] = (Msg){hwnd, msg, wp, lp, plat_ticks()};
}
int msgq_empty(void) { return qh == qt; }

int msgq_peek(uint32_t m, int remove) {
    if (qh == qt) return 0;
    Msg *e = &q[qh % 256];
    int32_t x, y; uint32_t b;
    plat_mouse(&x, &y, &b);
    WMEM32(m, e->hwnd); WMEM32(m + 4, e->msg); WMEM32(m + 8, e->wp); WMEM32(m + 12, e->lp);
    WMEM32(m + 16, e->time); WMEM32(m + 20, (uint32_t)x); WMEM32(m + 24, (uint32_t)y);
    if (remove) qh++;
    return 1;
}

typedef struct { uint32_t id, delay, cb, user, due; int periodic, live; } Timer;
static Timer timers[16];
static uint32_t next_id = 1;
static int in_timer;

uint32_t timer_add(uint32_t delay, uint32_t cb, uint32_t user, int periodic) {
    for (int i = 0; i < 16; i++)
        if (!timers[i].live) {
            timers[i] = (Timer){next_id++, delay ? delay : 1, cb, user, plat_ticks() + (delay ? delay : 1), periodic, 1};
            return timers[i].id;
        }
    return 0;
}
void timer_kill(uint32_t id) { for (int i = 0; i < 16; i++) if (timers[i].id == id) timers[i].live = 0; }

void timers_run(CPU *c) {
    if (in_timer) return;
    in_timer = 1;
    uint32_t now = plat_ticks();
    for (int i = 0; i < 16; i++) {
        Timer *t = &timers[i];
        if (!t->live || (int32_t)(now - t->due) < 0) continue;
        uint32_t args[5] = {t->id, 0, t->user, 0, 0};
        if (t->periodic) t->due = now + t->delay; else t->live = 0;
        guest_call(c, t->cb, 5, args, 0);
    }
    in_timer = 0;
}

uint32_t timers_next_due_ms(void) {
    uint32_t now = plat_ticks(), best = 50;
    for (int i = 0; i < 16; i++)
        if (timers[i].live) { int32_t d = (int32_t)(timers[i].due - now); if (d < 0) d = 0; if ((uint32_t)d < best) best = (uint32_t)d; }
    return best;
}
```

`platform/null.c`:
```c
#include <time.h>
#include "platform.h"
static uint8_t keys[256];
int plat_init(int headless) { (void)headless; return 0; }
void plat_pump(void) {}
void plat_wait(uint32_t ms) { struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L }; nanosleep(&ts, 0); }
uint32_t plat_ticks(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000); }
void plat_mouse(int32_t *x, int32_t *y, uint32_t *b) { *x = 320; *y = 240; *b = 0; }
void plat_warp_mouse(int32_t x, int32_t y) { (void)x; (void)y; }
const uint8_t *plat_keys(void) { return keys; }
void plat_present8(const uint8_t *p, int pitch, int w, int h, const uint8_t *pal) { (void)p; (void)pitch; (void)w; (void)h; (void)pal; }
void plat_present16(const uint16_t *p, int pitch, int w, int h) { (void)p; (void)pitch; (void)w; (void)h; }
void plat_frame_done(void) {}
```

- [ ] **Step 3: user32.c**

`win32/user32.c` (контракт — таблица «Окно и цикл сообщений» спецификации):
```c
#include <stdio.h>
#include <string.h>
#include "recomp.h"
#include "imports.h"
#include "msgq.h"
#include "platform.h"
#include "loader.h"

typedef struct { char cls[64]; uint32_t wndproc; int32_t x, y, w, h; uint32_t style, exstyle; int alive, created; } Wnd;
static Wnd wnd;                        /* одно окно гостя */
static char cls_name[64];
static uint32_t cls_wndproc;

static uint32_t send(CPU *c, uint32_t msg, uint32_t wp, uint32_t lp) {
    uint32_t a[4] = {GUEST_HWND, msg, wp, lp};
    return guest_call(c, wnd.wndproc, 4, a, 0);
}

static void pump(CPU *c) { plat_pump(); timers_run(c); }

static uint32_t RegisterClassA_(CPU *c) {
    uint32_t wc = ARG(0);
    cls_wndproc = MEM32(wc + 4);
    mem_read_block(MEM32(wc + 36), cls_name, 63);
    cls_name[63] = 0;
    return 0xC001;
}
static uint32_t FindWindowA_(CPU *c) { (void)c; return 0; }
static uint32_t CreateWindowExA_(CPU *c) {
    wnd.exstyle = ARG(0); wnd.style = ARG(3);
    wnd.x = (int32_t)ARG(4); wnd.y = (int32_t)ARG(5); wnd.w = (int32_t)ARG(6); wnd.h = (int32_t)ARG(7);
    wnd.wndproc = cls_wndproc; wnd.alive = 1;
    uint32_t cs = hostobj_alloc(48);       /* CREATESTRUCTA */
    WMEM32(cs + 0, ARG(11)); WMEM32(cs + 4, ARG(10)); WMEM32(cs + 8, ARG(9)); WMEM32(cs + 12, ARG(8)); WMEM32(cs + 16, (uint32_t)wnd.h); WMEM32(cs + 20, (uint32_t)wnd.w);
    WMEM32(cs + 24, (uint32_t)wnd.y); WMEM32(cs + 28, (uint32_t)wnd.x); WMEM32(cs + 32, wnd.style);
    WMEM32(cs + 36, ARG(2)); WMEM32(cs + 40, ARG(1)); WMEM32(cs + 44, wnd.exstyle);
    if (!send(c, 0x0081, 0, cs)) return 0;                     /* WM_NCCREATE */
    if ((int32_t)send(c, 0x0001, 0, cs) == -1) return 0;       /* WM_CREATE */
    return GUEST_HWND;
}
static uint32_t DefWindowProcA_(CPU *c) { return ARG(1) == 0x0081 ? 1u : 0u; }
static uint32_t DestroyWindow_(CPU *c) { send(c, 0x0002, 0, 0); wnd.alive = 0; return 1; }   /* WM_DESTROY, SDL-окно живо */
static uint32_t ShowWindow_(CPU *c) {
    /* Гипотеза (проверяется в задаче 14): флаг выхода из 0x459f60 ставится на активации. */
    send(c, 0x001C, 1, 0);                                     /* WM_ACTIVATEAPP(TRUE) */
    send(c, 0x0006, 1, 0);                                     /* WM_ACTIVATE(WA_ACTIVE) */
    send(c, 0x0007, 0, 0);                                     /* WM_SETFOCUS */
    return 0;
}
static uint32_t SetWindowPos_(CPU *c) {
    if (!(ARG(6) & 1)) { wnd.w = (int32_t)ARG(4); wnd.h = (int32_t)ARG(5); }   /* SWP_NOSIZE = 1 */
    if (!(ARG(6) & 2)) { wnd.x = (int32_t)ARG(2); wnd.y = (int32_t)ARG(3); }   /* SWP_NOMOVE = 2 */
    return 1;
}
static void put_rect(uint32_t r, int32_t l, int32_t t, int32_t rr, int32_t b) {
    WMEM32(r, (uint32_t)l); WMEM32(r + 4, (uint32_t)t); WMEM32(r + 8, (uint32_t)rr); WMEM32(r + 12, (uint32_t)b);
}
static uint32_t GetWindowRect_(CPU *c) { put_rect(ARG(1), wnd.x, wnd.y, wnd.x + wnd.w, wnd.y + wnd.h); return 1; }
static uint32_t GetClientRect_(CPU *c) { put_rect(ARG(1), 0, 0, wnd.w, wnd.h); return 1; }
static uint32_t ClientToScreen_(CPU *c) {
    uint32_t p = ARG(1);
    WMEM32(p, MEM32(p) + (uint32_t)wnd.x); WMEM32(p + 4, MEM32(p + 4) + (uint32_t)wnd.y);
    return 1;
}
static uint32_t AdjustWindowRectEx_(CPU *c) { (void)c; return 1; }
static uint32_t SetWindowLongA_(CPU *c) {
    uint32_t old = 0;
    if ((int32_t)ARG(1) == -16) { old = wnd.style; wnd.style = ARG(2); }
    else if ((int32_t)ARG(1) == -20) { old = wnd.exstyle; wnd.exstyle = ARG(2); }
    else if ((int32_t)ARG(1) == -4) { old = wnd.wndproc; wnd.wndproc = ARG(2); }
    return old;
}
static uint32_t GetWindowLongA_(CPU *c) {
    int32_t i = (int32_t)ARG(1);
    return i == -16 ? wnd.style : i == -20 ? wnd.exstyle : i == -4 ? wnd.wndproc : 0;
}
static uint32_t GetSystemMetrics_(CPU *c) { uint32_t i = ARG(0); return i == 0 ? 640u : i == 1 ? 480u : 0u; }

static uint32_t PeekMessageA_(CPU *c) { pump(c); return (uint32_t)msgq_peek(ARG(0), ARG(4) & 1u); }
static uint32_t GetMessageA_(CPU *c) {
    for (;;) {
        pump(c);
        if (msgq_peek(ARG(0), 1)) return MEM32(ARG(0) + 4) == 0x0012 ? 0u : 1u;   /* WM_QUIT */
        plat_wait(timers_next_due_ms());
    }
}
static uint32_t WaitMessage_(CPU *c) {
    for (;;) { pump(c); if (!msgq_empty()) return 1; plat_wait(timers_next_due_ms()); }
}
static uint32_t MsgWaitForMultipleObjects_(CPU *c) {
    uint32_t deadline = plat_ticks() + ARG(3);
    for (;;) {
        pump(c);
        if (!msgq_empty()) return ARG(0);                      /* WAIT_OBJECT_0 + nCount */
        if (ARG(3) != 0xffffffffu && (int32_t)(plat_ticks() - deadline) >= 0) return 0x102;   /* WAIT_TIMEOUT */
        plat_wait(timers_next_due_ms());
    }
}
static uint32_t TranslateMessage_(CPU *c) {
    uint32_t m = ARG(0);
    if (MEM32(m + 4) == 0x0100) {                              /* WM_KEYDOWN */
        uint32_t vk = MEM32(m + 8);
        if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') || vk == ' ' || vk == 13)
            msgq_post(MEM32(m), 0x0102, vk >= 'A' && vk <= 'Z' ? vk + 32 : vk, MEM32(m + 12));   /* WM_CHAR */
    }
    return 1;
}
static uint32_t DispatchMessageA_(CPU *c) {
    uint32_t m = ARG(0);
    if (!wnd.wndproc) return 0;
    uint32_t a[4] = {MEM32(m), MEM32(m + 4), MEM32(m + 8), MEM32(m + 12)};
    return guest_call(c, wnd.wndproc, 4, a, 0);
}
static uint32_t PostMessageA_(CPU *c) { msgq_post(ARG(0), ARG(1), ARG(2), ARG(3)); return 1; }
static uint32_t PostQuitMessage_(CPU *c) { msgq_post(0, 0x0012, ARG(0), 0); return 0; }
static uint32_t GetCursorPos_(CPU *c) {
    int32_t x, y; uint32_t b;
    plat_mouse(&x, &y, &b);
    WMEM32(ARG(0), (uint32_t)(x + wnd.x)); WMEM32(ARG(0) + 4, (uint32_t)(y + wnd.y));
    return 1;
}
static uint32_t SetCursorPos_(CPU *c) { plat_warp_mouse((int32_t)ARG(0) - wnd.x, (int32_t)ARG(1) - wnd.y); return 1; }
static uint32_t GetKeyState_(CPU *c) { (void)c; return 0; }
static uint32_t SwapMouseButton_(CPU *c) { (void)c; return 0; }
static uint32_t LoadStringA_(CPU *c) {
    char buf[1024];
    uint32_t n = loader_find_resource_string(ARG(1), buf, sizeof buf);
    if (ARG(3) == 0) return 0;
    if (n >= ARG(3)) n = ARG(3) - 1;
    mem_write_block(ARG(2), buf, n);
    WMEM8(ARG(2) + n, 0);
    return n;
}
static uint32_t MessageBoxA_(CPU *c) {
    char t[512] = {0}, cap[128] = {0};
    if (ARG(1)) mem_read_block(ARG(1), t, (mem_strlen(ARG(1)) < 511) ? mem_strlen(ARG(1)) : 511);
    if (ARG(2)) mem_read_block(ARG(2), cap, (mem_strlen(ARG(2)) < 127) ? mem_strlen(ARG(2)) : 127);
    fprintf(stderr, "[MessageBox] %s: %s\n", cap, t);
    return 1;                                                  /* IDOK */
}
static uint32_t MessageBoxW_(CPU *c) {
    char t[512]; uint32_t i = 0, p = ARG(1);
    while (p && i < 511 && MEM16(p + 2 * i)) { t[i] = (char)MEM16(p + 2 * i); i++; }
    t[i] = 0;
    fprintf(stderr, "[MessageBoxW] %s\n", t);
    return 1;
}
static uint32_t wsprintfA_(CPU *c) {
    /* cdecl, переменное число аргументов: поддерживаются %s %d %u %x %X %c %%. */
    uint32_t out = ARG(0), fmt = ARG(1), ai = 2, o = 0;
    char buf[1024];
    for (uint32_t i = 0; MEM8(fmt + i) && o < sizeof buf - 32; i++) {
        char ch = (char)MEM8(fmt + i);
        if (ch != '%') { buf[o++] = ch; continue; }
        char spec[16] = "%"; int k = 1;
        while (k < 14) { ch = (char)MEM8(fmt + ++i); spec[k++] = ch; if (strchr("sduxXc%", ch)) break; }
        spec[k] = 0;
        if (ch == '%') { buf[o++] = '%'; continue; }
        if (ch == 's') { char s[256]; uint32_t a = ARG(ai++), n = mem_strlen(a); if (n > 255) n = 255; mem_read_block(a, s, n); s[n] = 0; o += (uint32_t)snprintf(buf + o, sizeof buf - o, spec, s); }
        else o += (uint32_t)snprintf(buf + o, sizeof buf - o, spec, ARG(ai++));
    }
    buf[o] = 0;
    mem_write_block(out, buf, o + 1);
    return o;
}
static uint32_t Ret1_(CPU *c) { (void)c; return 1; }
static uint32_t Ret0_(CPU *c) { (void)c; return 0; }
static uint32_t RetHwnd_(CPU *c) { (void)c; return GUEST_HWND; }
static uint32_t SetRect_(CPU *c) { put_rect(ARG(0), (int32_t)ARG(1), (int32_t)ARG(2), (int32_t)ARG(3), (int32_t)ARG(4)); return 1; }
static uint32_t GetDC_(CPU *c) { (void)c; return 0x00010200u; }

static const ImportDef defs[] = {
    {"USER32.dll", "RegisterClassA", RegisterClassA_, 1, STDCALL},
    {"USER32.dll", "FindWindowA", FindWindowA_, 2, STDCALL},
    {"USER32.dll", "CreateWindowExA", CreateWindowExA_, 12, STDCALL},
    {"USER32.dll", "DefWindowProcA", DefWindowProcA_, 4, STDCALL},
    {"USER32.dll", "DestroyWindow", DestroyWindow_, 1, STDCALL},
    {"USER32.dll", "ShowWindow", ShowWindow_, 2, STDCALL},
    {"USER32.dll", "UpdateWindow", Ret1_, 1, STDCALL},
    {"USER32.dll", "BringWindowToTop", Ret1_, 1, STDCALL},
    {"USER32.dll", "SetWindowPos", SetWindowPos_, 7, STDCALL},
    {"USER32.dll", "LockWindowUpdate", Ret1_, 1, STDCALL},
    {"USER32.dll", "SetWindowTextA", Ret1_, 2, STDCALL},
    {"USER32.dll", "SetWindowLongA", SetWindowLongA_, 3, STDCALL},
    {"USER32.dll", "GetWindowLongA", GetWindowLongA_, 2, STDCALL},
    {"USER32.dll", "AdjustWindowRectEx", AdjustWindowRectEx_, 4, STDCALL},
    {"USER32.dll", "GetWindowRect", GetWindowRect_, 2, STDCALL},
    {"USER32.dll", "GetClientRect", GetClientRect_, 2, STDCALL},
    {"USER32.dll", "ClientToScreen", ClientToScreen_, 2, STDCALL},
    {"USER32.dll", "GetSystemMetrics", GetSystemMetrics_, 1, STDCALL},
    {"USER32.dll", "PeekMessageA", PeekMessageA_, 5, STDCALL},
    {"USER32.dll", "GetMessageA", GetMessageA_, 4, STDCALL},
    {"USER32.dll", "WaitMessage", WaitMessage_, 0, STDCALL},
    {"USER32.dll", "MsgWaitForMultipleObjects", MsgWaitForMultipleObjects_, 5, STDCALL},
    {"USER32.dll", "TranslateMessage", TranslateMessage_, 1, STDCALL},
    {"USER32.dll", "DispatchMessageA", DispatchMessageA_, 1, STDCALL},
    {"USER32.dll", "PostMessageA", PostMessageA_, 4, STDCALL},
    {"USER32.dll", "PostQuitMessage", PostQuitMessage_, 1, STDCALL},
    {"USER32.dll", "GetCursorPos", GetCursorPos_, 1, STDCALL},
    {"USER32.dll", "SetCursorPos", SetCursorPos_, 2, STDCALL},
    {"USER32.dll", "SetCapture", RetHwnd_, 1, STDCALL},
    {"USER32.dll", "ReleaseCapture", Ret1_, 0, STDCALL},
    {"USER32.dll", "ShowCursor", Ret0_, 1, STDCALL},
    {"USER32.dll", "SetCursor", Ret0_, 1, STDCALL},
    {"USER32.dll", "LoadCursorFromFileA", Ret0_, 1, STDCALL},
    {"USER32.dll", "LoadIconA", Ret1_, 2, STDCALL},
    {"USER32.dll", "LoadImageA", Ret1_, 6, STDCALL},
    {"USER32.dll", "GetKeyState", GetKeyState_, 1, STDCALL},
    {"USER32.dll", "SwapMouseButton", SwapMouseButton_, 1, STDCALL},
    {"USER32.dll", "SystemParametersInfoA", Ret1_, 4, STDCALL},
    {"USER32.dll", "LoadStringA", LoadStringA_, 4, STDCALL},
    {"USER32.dll", "MessageBoxA", MessageBoxA_, 4, STDCALL},
    {"USER32.dll", "MessageBoxW", MessageBoxW_, 4, STDCALL},
    {"USER32.dll", "wsprintfA", wsprintfA_, 0, CDECL_},
    {"USER32.dll", "SetRect", SetRect_, 5, STDCALL},
    {"USER32.dll", "GetDesktopWindow", RetHwnd_, 0, STDCALL},
    {"USER32.dll", "GetDC", GetDC_, 1, STDCALL},
    {"USER32.dll", "ReleaseDC", Ret1_, 2, STDCALL},
    {"USER32.dll", "GetActiveWindow", RetHwnd_, 0, STDCALL},
    {"USER32.dll", "GetLastActivePopup", RetHwnd_, 1, STDCALL},
};

void user32_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }
```

- [ ] **Step 4: misc.c — gdi32, advapi32, winmm, ole32, динамическая загрузка**

`win32/misc.c`:
```c
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "recomp.h"
#include "imports.h"
#include "msgq.h"
#include "platform.h"

uint32_t k32_module_by_name(const char *n);
uint32_t com_create_instance(CPU *c, uint32_t clsid, uint32_t iid, uint32_t out);   /* dx/com.c, задача 11 */

static uint32_t Ret0_(CPU *c) { (void)c; return 0; }
static uint32_t Ret1_(CPU *c) { (void)c; return 1; }
static uint32_t GetDeviceCaps_(CPU *c) {
    switch (ARG(1)) { case 8: return 640; case 10: return 480; case 12: return 8; case 14: return 1; default: return 0; }  /* HORZRES, VERTRES, BITSPIXEL, PLANES */
}
static uint32_t RegNotFound_(CPU *c) { (void)c; return 2; }        /* ERROR_FILE_NOT_FOUND */
static uint32_t RegCreateKeyExA_(CPU *c) { if (ARG(7)) WMEM32(ARG(7), 0x80001000u); if (ARG(8)) WMEM32(ARG(8), 1); return 0; }
static uint32_t timeSetEvent_(CPU *c) { return timer_add(ARG(0), ARG(2), ARG(3), ARG(4) & 1u); }
static uint32_t timeKillEvent_(CPU *c) { timer_kill(ARG(0)); return 0; }
static uint32_t timeGetTime_(CPU *c) { (void)c; return plat_ticks(); }
static uint32_t joyGetDevCapsA_(CPU *c) { (void)c; return 167; }  /* JOYERR_UNPLUGGED */
static uint32_t CoCreateInstance_(CPU *c) { return com_create_instance(c, ARG(0), ARG(3), ARG(4)); }
static uint32_t LoadLibraryA_(CPU *c) {
    char n[128]; uint32_t len = mem_strlen(ARG(0)); if (len > 127) len = 127;
    mem_read_block(ARG(0), n, len); n[len] = 0;
    uint32_t h = k32_module_by_name(n);
    fprintf(stderr, "[LoadLibraryA] %s -> 0x%08x\n", n, h);
    return h;
}
static const char *module_dll(uint32_t h) {
    static const char *names[] = {"KERNEL32.dll", "USER32.dll", "DDRAW.dll", "DINPUT.dll", "DMUSIC.dll", "GDI32.dll", "WINMM.dll"};
    for (unsigned i = 0; i < 7; i++) if (h == 0x0fff0000u - 0x10000u * i) return names[i];
    return NULL;
}
static uint32_t GetProcAddress_(CPU *c) {
    const char *dll = ARG(0) == 0x400000u ? "tankEngl.exe" : module_dll(ARG(0));
    if (!dll || ARG(1) < 0x10000u) return 0;
    char n[128]; uint32_t len = mem_strlen(ARG(1)); if (len > 127) len = 127;
    mem_read_block(ARG(1), n, len); n[len] = 0;
    if (!import_find(dll, n)) { fprintf(stderr, "[GetProcAddress] %s!%s -> NULL\n", dll, n); return 0; }
    return thunk_for_import(dll, n);
}

static const ImportDef defs[] = {
    {"GDI32.dll", "GetDeviceCaps", GetDeviceCaps_, 2, STDCALL},
    {"GDI32.dll", "GetStockObject", Ret1_, 1, STDCALL},
    {"GDI32.dll", "CreateCompatibleDC", Ret1_, 1, STDCALL},
    {"GDI32.dll", "SelectObject", Ret1_, 2, STDCALL},
    {"GDI32.dll", "DeleteDC", Ret1_, 1, STDCALL},
    {"GDI32.dll", "DeleteObject", Ret1_, 1, STDCALL},
    {"GDI32.dll", "BitBlt", Ret1_, 9, STDCALL},
    {"ADVAPI32.dll", "RegOpenKeyExA", RegNotFound_, 5, STDCALL},
    {"ADVAPI32.dll", "RegOpenKeyA", RegNotFound_, 3, STDCALL},
    {"ADVAPI32.dll", "RegQueryValueExA", RegNotFound_, 6, STDCALL},
    {"ADVAPI32.dll", "RegQueryInfoKeyA", RegNotFound_, 12, STDCALL},
    {"ADVAPI32.dll", "RegEnumKeyExA", RegNotFound_, 8, STDCALL},
    {"ADVAPI32.dll", "RegEnumValueA", RegNotFound_, 8, STDCALL},
    {"ADVAPI32.dll", "RegCreateKeyExA", RegCreateKeyExA_, 9, STDCALL},
    {"ADVAPI32.dll", "RegSetValueExA", Ret0_, 6, STDCALL},
    {"ADVAPI32.dll", "RegCloseKey", Ret0_, 1, STDCALL},
    {"WINMM.dll", "timeSetEvent", timeSetEvent_, 5, STDCALL},
    {"WINMM.dll", "timeKillEvent", timeKillEvent_, 1, STDCALL},
    {"WINMM.dll", "timeBeginPeriod", Ret0_, 1, STDCALL},
    {"WINMM.dll", "timeEndPeriod", Ret0_, 1, STDCALL},
    {"WINMM.dll", "timeGetTime", timeGetTime_, 0, STDCALL},
    {"WINMM.dll", "joyGetDevCapsA", joyGetDevCapsA_, 3, STDCALL},
    {"ole32.dll", "CoInitialize", Ret0_, 1, STDCALL},
    {"ole32.dll", "CoUninitialize", Ret0_, 0, STDCALL},
    {"ole32.dll", "CoCreateInstance", CoCreateInstance_, 5, STDCALL},
    {"KERNEL32.dll", "LoadLibraryA", LoadLibraryA_, 1, STDCALL},
    {"KERNEL32.dll", "FreeLibrary", Ret1_, 1, STDCALL},
    {"KERNEL32.dll", "GetProcAddress", GetProcAddress_, 2, STDCALL},
};

void misc_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }
```

До задачи 11 в `dx/com.c` нет: добавить временную реализацию в `win32/misc.c` под `#ifndef HAVE_DX`:
```c
#ifndef HAVE_DX
uint32_t com_create_instance(CPU *c, uint32_t clsid, uint32_t iid, uint32_t out) {
    (void)iid; WMEM32(out, 0);
    fatal(c, "CoCreateInstance before DirectX layer: CLSID Data1=0x%08x", MEM32(clsid));
}
#endif
```

`src/modules.c`:
```c
void user32_register(void);
void misc_register(void);
void modules_register_all(void) {
    user32_register();
    misc_register();
}
```

`src/main.c`: перед `mem_init()` вызвать `plat_init(g_headless)` (`#include "platform.h"`).

- [ ] **Step 5: CMake, тесты**

Добавить в `CMakeLists.txt`:
```cmake
target_sources(rt PRIVATE win32/user32.c win32/misc.c win32/msgq.c)
target_include_directories(rt PUBLIC platform)
add_library(plat_null STATIC platform/null.c)
target_include_directories(plat_null PUBLIC platform)
target_link_libraries(tanktics plat_null)
target_link_libraries(test_loader plat_null)
target_link_libraries(test_heap plat_null)
add_executable(test_msgq tests/c/test_msgq.c)
target_link_libraries(test_msgq rt gen rt plat_null)
add_test(NAME msgq COMMAND test_msgq)
```

Изменить `tests/boot/test_boot.sh`: ожидаемая остановка теперь — `CoCreateInstance before DirectX layer` или `unimplemented: DDRAW` /
`unimplemented: DINPUT`; обновить последнюю проверку на `grep -qE "before DirectX layer|unimplemented: (DDRAW|DINPUT|DMUSIC)"`.

Run:
```bash
cmake -S . -B build/cmake >/dev/null && cmake --build build/cmake -j 2>&1 | grep -E ' error'; (cd build/cmake && ctest --output-on-failure)
tests/boot/test_boot.sh
```
Expected: все ctest Passed; boot — PASS (запуск дошёл до DirectX). Если `[MessageBox]` в логе раньше — прочитать текст,
это подсказка, какой ответ импорта гость считает неправильным.

- [ ] **Step 6: Commit**

```bash
git add win32/user32.c win32/misc.c win32/msgq.h win32/msgq.c platform/platform.h platform/null.c tests/c/test_msgq.c src/modules.c src/main.c CMakeLists.txt tests/boot/test_boot.sh
git commit -m "Add window, message queue, timers and misc Win32 imports"
```

---

### Task 11: COM, DirectDraw, DirectInput, DirectMusic

**Files:**
- Create: `dx/com.h`, `dx/com.c`, `dx/ddraw.c`, `dx/dinput.c`, `dx/dmusic.c`, `audio/mss32.c`, `tests/c/test_ddraw.c`
- Modify: `win32/misc.c` (убрать заглушку `#ifndef HAVE_DX`), `src/modules.c`, `CMakeLists.txt`

**Interfaces:**
- Produces:
  - `dx/com.h`:
    ```c
    typedef struct { const char *name; HostFn fn; uint8_t nargs; } Method;   /* nargs включает this */
    uint32_t com_vtable(const char *iface, const Method *m, unsigned n);     /* гостевой адрес таблицы */
    uint32_t com_object(uint32_t vtbl, void *host);                          /* гостевой объект: [0]=vtbl, [4]=id */
    void *com_host(uint32_t obj);
    int guid_eq(uint32_t g, uint32_t d1, uint16_t d2, uint16_t d3, const uint8_t d4[8]);
    uint32_t com_create_instance(CPU *c, uint32_t clsid, uint32_t iid, uint32_t out);
    uint32_t com_release(uint32_t obj);   /* счётчик в host-структуре: первое поле uint32_t refs */
    ```
    Каждая host-структура COM-объекта начинается с `uint32_t refs;`.
  - `dx/ddraw.c`: `uint32_t ddraw_create(int version);` (version 1 или 2), `void ddraw_register(void);`
    экспорт `DDRAW.dll!DirectDrawCreate` (3 аргумента), `DDRAW.dll!DirectDrawEnumerateA` (2).
    Показ кадра: `static void present(Surface *s)` → `plat_present8`/`plat_present16` + `plat_frame_done()`.
  - `dx/dinput.c`: `DINPUT.dll!DirectInputCreateA` (4), `void dinput_register(void);`.
  - `dx/dmusic.c`: `uint32_t dmusic_create(void);` — объект с `IUnknown`.
  - `audio/mss32.c`: все 38 импортов `mss32.dll` (имена с `@N`: `_AIL_startup@0` и т. д.), успех и тишина.
- Порядок методов и число аргументов — по заголовкам DirectX 6 (см. таблицы ниже).

Таблицы методов (число аргументов без `this`):
- IUnknown: QueryInterface 2, AddRef 0, Release 0.
- IDirectDraw (DD1): Compact 0, CreateClipper 3, CreatePalette 4, CreateSurface 3, DuplicateSurface 2, EnumDisplayModes 4,
  EnumSurfaces 4, FlipToGDISurface 0, GetCaps 2, GetDisplayMode 1, GetFourCCCodes 2, GetGDISurface 1, GetMonitorFrequency 1,
  GetScanLine 1, GetVerticalBlankStatus 1, Initialize 1, RestoreDisplayMode 0, SetCooperativeLevel 2, SetDisplayMode 3,
  WaitForVerticalBlank 2.
- IDirectDraw2: как DD1, но SetDisplayMode 5, плюс GetAvailableVidMem 3.
- IDirectDrawSurface (1): AddAttachedSurface 1, AddOverlayDirtyRect 1, Blt 5, BltBatch 3, BltFast 5, DeleteAttachedSurface 2,
  EnumAttachedSurfaces 2, EnumOverlayZOrders 3, Flip 2, GetAttachedSurface 2, GetBltStatus 1, GetCaps 1, GetClipper 1,
  GetColorKey 2, GetDC 1, GetFlipStatus 1, GetOverlayPosition 2, GetPalette 1, GetPixelFormat 1, GetSurfaceDesc 1,
  Initialize 2, IsLost 0, Lock 4, ReleaseDC 1, Restore 0, SetClipper 1, SetColorKey 2, SetOverlayPosition 2, SetPalette 1,
  Unlock 1, UpdateOverlay 5, UpdateOverlayDisplay 1, UpdateOverlayZOrder 2.
  Surface2 = Surface1 + GetDDInterface 1, PageLock 1, PageUnlock 1; Surface3 = Surface2 + SetSurfaceDesc 2.
  Проверка по `ExDoFlip` (0x45a6d0): Flip = +0x2c, Blt = +0x14, Lock = +0x64, Unlock = +0x80.
- IDirectDrawPalette: GetCaps 1, GetEntries 4, Initialize 3, SetEntries 4.
- IDirectDrawClipper: GetClipList 3, GetHWnd 1, Initialize 2, IsClipListChanged 1, SetClipList 2, SetHWnd 2.
- IDirectInputA: CreateDevice 3, EnumDevices 4, GetDeviceStatus 1, RunControlPanel 2, Initialize 2.
- IDirectInputDeviceA: GetCapabilities 1, EnumObjects 3, GetProperty 2, SetProperty 2, Acquire 0, Unacquire 0,
  GetDeviceState 2, GetDeviceData 4, SetDataFormat 1, SetEventNotification 1, SetCooperativeLevel 2, GetObjectInfo 3,
  GetDeviceInfo 1, RunControlPanel 2, Initialize 3.

GUID (Data1-Data2-Data3, Data4): `IID_IUnknown` 00000000-0000-0000-C000-000000000046;
`IID_IDirectDraw` 6c14db80-a733-11ce-a521-0020af0be560; `IID_IDirectDraw2` b3a6f3e0-2b43-11cf-a2de-00aa00b93356;
`IID_IDirectDraw4` 9c59509a-39bd-11d1-8c4a-00c04fd930c5; `IID_IDirectDrawSurface` 6c14db81-a733-11ce-a521-0020af0be560;
`IID_IDirectDrawSurface2` 57805885-6eec-11cf-9441-a82303c10e27; `IID_IDirectDrawSurface3` da044e00-69b2-11d0-a1d5-00aa00b8dfbb;
`CLSID_DirectDraw` d7b70ee0-4340-11cf-b063-0020afc2cd35; `CLSID_DirectMusic` 636b9f10-0c7d-11d1-95b2-0020afdc7421;
`CLSID_FilterGraph` e436ebb3-524f-11ce-9f53-0020af0ba770; `GUID_SysMouse` 6f1d2b60-d5a0-11cf-bfc7-444553540000;
`GUID_SysKeyboard` 6f1d2b61-d5a0-11cf-bfc7-444553540000.
Сравнение по Data1 достаточно внутри одного семейства; `guid_eq` сравнивает все 16 байт.

Структура `DDSURFACEDESC` (0x6c): dwSize 0x00, dwFlags 0x04, dwHeight 0x08, dwWidth 0x0c, lPitch 0x10, dwBackBufferCount 0x14,
dwRefreshRate 0x18, dwAlphaBitDepth 0x1c, dwReserved 0x20, lpSurface 0x24, ddckCKDestOverlay 0x28, ddckCKDestBlt 0x30,
ddckCKSrcOverlay 0x38, ddckCKSrcBlt 0x40, ddpfPixelFormat 0x48 (dwSize, dwFlags 0x4c, dwFourCC 0x50, dwRGBBitCount 0x54,
dwRBitMask 0x58, dwGBitMask 0x5c, dwBBitMask 0x60, dwRGBAlphaBitMask 0x64), ddsCaps 0x68.
Флаги: DDSD_CAPS 1, DDSD_HEIGHT 2, DDSD_WIDTH 4, DDSD_PITCH 8, DDSD_BACKBUFFERCOUNT 0x20, DDSD_LPSURFACE 0x800, DDSD_PIXELFORMAT 0x1000.
Caps: DDSCAPS_BACKBUFFER 4, DDSCAPS_COMPLEX 8, DDSCAPS_FLIP 0x10, DDSCAPS_OFFSCREENPLAIN 0x40, DDSCAPS_PRIMARYSURFACE 0x200,
DDSCAPS_SYSTEMMEMORY 0x800, DDSCAPS_VIDEOMEMORY 0x4000. DDPF_PALETTEINDEXED8 0x20, DDPF_RGB 0x40.
`DDCAPS` (0x17c): dwSize 0, dwCaps 4 (DDCAPS_BLT 0x40 | DDCAPS_BLTCOLORFILL 0x04000000 | DDCAPS_PALETTE 0x02000000),
dwPalCaps 0x18 (DDPCAPS_8BIT 4), dwVidMemTotal 0x3c, dwVidMemFree 0x40 (8 МБ).
Коды: DD_OK 0, E_NOINTERFACE 0x80004002, DDERR_INVALIDPARAMS 0x80070057, REGDB_E_CLASSNOTREG 0x80040154, E_FAIL 0x80004005.

- [ ] **Step 1: Тест DirectDraw**

`tests/c/test_ddraw.c`:
```c
#include "recomp.h"
#include "imports.h"
#include "com.h"
#include "test.h"

void ddraw_register(void);
uint32_t ddraw_create(int version);

static uint32_t call_method(CPU *c, uint32_t obj, unsigned idx, int argc, const uint32_t *args) {
    uint32_t a[8]; a[0] = obj;
    for (int i = 0; i < argc; i++) a[i + 1] = args[i];
    return guest_call(c, MEM32(MEM32(obj) + 4 * idx), argc + 1, a, 0);
}

int main(void) {
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001ffff0;
    ddraw_register();
    uint32_t dd = ddraw_create(2);
    uint32_t desc = hostobj_alloc(0x6c), out = hostobj_alloc(4);
    WMEM32(desc, 0x6c); WMEM32(desc + 4, 1 | 0x20); WMEM32(desc + 0x14, 1);
    WMEM32(desc + 0x68, 0x200 | 0x8 | 0x10);                   /* primary | complex | flip */
    uint32_t a1[] = {640, 480, 8, 0, 0};
    CHECK_EQ(call_method(&c, dd, 21, 5, a1), 0);               /* SetDisplayMode(640,480,8,0,0) */
    uint32_t a2[] = {desc, out, 0};
    CHECK_EQ(call_method(&c, dd, 6, 3, a2), 0);                /* CreateSurface */
    uint32_t prim = MEM32(out);
    uint32_t lk = hostobj_alloc(0x6c);
    WMEM32(lk, 0x6c);
    uint32_t a3[] = {0, lk, 1, 0};
    CHECK_EQ(call_method(&c, prim, 25, 4, a3), 0);             /* Lock */
    CHECK_EQ(MEM32(lk + 0x10), 640);                            /* lPitch */
    uint32_t pix = MEM32(lk + 0x24);
    CHECK(pix >= 0x40000000u && pix < 0x50000000u);
    CHECK_EQ(MEM32(lk + 0x54), 8);
    CHECK_EQ(c.ESP, 0x001ffff0);
    TEST_MAIN_END;
}
```

- [ ] **Step 2: com.c**

`dx/com.h`:
```c
#pragma once
#include "recomp.h"
#include "imports.h"
typedef struct { const char *name; HostFn fn; uint8_t nargs; } Method;
uint32_t com_vtable(const char *iface, const Method *m, unsigned n);
uint32_t com_object(uint32_t vtbl, void *host);
void *com_host(uint32_t obj);
int guid_eq(uint32_t g, uint32_t d1, uint16_t d2, uint16_t d3, const uint8_t d4[8]);
uint32_t com_create_instance(CPU *c, uint32_t clsid, uint32_t iid, uint32_t out);
#define THIS_HOST(T) ((T *)com_host(ARG(0)))
```

`dx/com.c`:
```c
#include <stdio.h>
#include <string.h>
#include "com.h"

uint32_t ddraw_create(int version);
uint32_t dmusic_create(void);

static void *objs[4096];
static uint32_t nobjs = 1;

uint32_t com_vtable(const char *iface, const Method *m, unsigned n) {
    uint32_t vt = hostobj_alloc(4 * n);
    for (unsigned i = 0; i < n; i++) {
        char label[96];
        snprintf(label, sizeof label, "%s::%s", iface, m[i].name);
        WMEM32(vt + 4 * i, thunk_new(label, m[i].fn, m[i].nargs, STDCALL));
    }
    return vt;
}

uint32_t com_object(uint32_t vtbl, void *host) {
    uint32_t o = hostobj_alloc(8);
    WMEM32(o, vtbl);
    WMEM32(o + 4, nobjs);
    objs[nobjs++] = host;
    return o;
}

void *com_host(uint32_t obj) { uint32_t id = MEM32(obj + 4); return id < nobjs ? objs[id] : NULL; }

int guid_eq(uint32_t g, uint32_t d1, uint16_t d2, uint16_t d3, const uint8_t d4[8]) {
    if (MEM32(g) != d1 || MEM16(g + 4) != d2 || MEM16(g + 6) != d3) return 0;
    for (int i = 0; i < 8; i++) if (MEM8(g + 8 + i) != d4[i]) return 0;
    return 1;
}

uint32_t com_create_instance(CPU *c, uint32_t clsid, uint32_t iid, uint32_t out) {
    (void)c; (void)iid;
    uint32_t d1 = MEM32(clsid);
    WMEM32(out, 0);
    if (d1 == 0xd7b70ee0u) { WMEM32(out, ddraw_create(2)); return 0; }     /* CLSID_DirectDraw → IDirectDraw2 */
    if (d1 == 0x636b9f10u) { WMEM32(out, dmusic_create()); return 0; }     /* CLSID_DirectMusic */
    if (d1 == 0xe436ebb3u) { fprintf(stderr, "[COM] FilterGraph -> E_FAIL (movies skipped)\n"); return 0x80004005u; }
    fprintf(stderr, "[COM] CoCreateInstance CLSID %08x -> REGDB_E_CLASSNOTREG\n", d1);
    return 0x80040154u;
}
```

- [ ] **Step 3: dmusic.c и mss32.c**

`dx/dmusic.c`:
```c
#include <stdlib.h>
#include "com.h"
typedef struct { uint32_t refs; } DMusic;
static uint32_t vt;
static uint32_t QI(CPU *c) { WMEM32(ARG(2), ARG(0)); THIS_HOST(DMusic)->refs++; return 0; }
static uint32_t AddRef(CPU *c) { return ++THIS_HOST(DMusic)->refs; }
static uint32_t Release(CPU *c) { DMusic *d = THIS_HOST(DMusic); return d->refs ? --d->refs : 0; }
static const Method m[] = { {"QueryInterface", QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1} };
uint32_t dmusic_create(void) {
    if (!vt) vt = com_vtable("IDirectMusic", m, 3);
    DMusic *d = calloc(1, sizeof *d); d->refs = 1;
    return com_object(vt, d);
}
```

`audio/mss32.c`:
```c
#include "recomp.h"
#include "imports.h"
/* Веха 1: Miles отвечает «успешно» и молчит. Дескрипторы — ненулевые константы. */
static uint32_t Ok1(CPU *c) { (void)c; return 1; }
static uint32_t Ok0(CPU *c) { (void)c; return 0; }
static uint32_t Handle(CPU *c) { (void)c; return 0x00010300u; }
static uint32_t WaveOutOpen(CPU *c) { if (ARG(0)) WMEM32(ARG(0), 0x00010300u); return 0; }
static uint32_t Tracks(CPU *c) { (void)c; return 0; }
#define D(n, f, a) {"mss32.dll", n, f, a, STDCALL}
static const ImportDef defs[] = {
    D("_AIL_startup@0", Ok1, 0), D("_AIL_shutdown@0", Ok0, 0), D("_AIL_set_preference@8", Ok0, 2),
    D("_AIL_waveOutOpen@16", WaveOutOpen, 4), D("_AIL_waveOutClose@4", Ok0, 1),
    D("_AIL_digital_configuration@16", Ok0, 4), D("_AIL_set_digital_master_volume@8", Ok0, 2),
    D("_AIL_allocate_sample_handle@4", Handle, 1), D("_AIL_release_sample_handle@4", Ok0, 1),
    D("_AIL_init_sample@4", Ok0, 1), D("_AIL_set_sample_type@12", Ok0, 3), D("_AIL_set_sample_address@12", Ok0, 3),
    D("_AIL_set_sample_playback_rate@8", Ok0, 2), D("_AIL_set_sample_volume@8", Ok0, 2), D("_AIL_set_sample_pan@8", Ok0, 2),
    D("_AIL_set_sample_loop_count@8", Ok0, 2), D("_AIL_start_sample@4", Ok0, 1), D("_AIL_end_sample@4", Ok0, 1),
    D("_AIL_sample_status@4", Ok0, 1), D("_AIL_sample_playback_rate@4", Ok0, 1), D("_AIL_sample_volume@4", Ok0, 1),
    D("_AIL_open_stream@12", Handle, 3), D("_AIL_close_stream@4", Ok0, 1), D("_AIL_start_stream@4", Ok0, 1),
    D("_AIL_pause_stream@8", Ok0, 2), D("_AIL_set_stream_volume@8", Ok0, 2), D("_AIL_stream_status@4", Ok0, 1),
    D("_AIL_mem_free_lock@4", Ok0, 1),
    D("_AIL_redbook_open@4", Handle, 1), D("_AIL_redbook_close@4", Ok0, 1), D("_AIL_redbook_tracks@4", Tracks, 1),
    D("_AIL_redbook_track_info@16", Ok0, 4), D("_AIL_redbook_play@12", Ok0, 3), D("_AIL_redbook_stop@4", Ok0, 1),
    D("_AIL_redbook_status@4", Ok0, 1), D("_AIL_redbook_position@4", Ok0, 1), D("_AIL_redbook_volume@4", Ok0, 1),
    D("_AIL_redbook_set_volume@8", Ok0, 2),
};
void mss32_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }
```

- [ ] **Step 4: ddraw.c**

`dx/ddraw.c`:
```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "com.h"
#include "platform.h"

typedef struct Palette { uint32_t refs; uint8_t rgbx[256 * 4]; } Palette;
typedef struct Surface {
    uint32_t refs; uint32_t w, h, bpp, pitch, pixels, caps;
    struct Surface *back; uint32_t back_obj; Palette *pal; uint32_t self_obj;
} Surface;
typedef struct { uint32_t refs; int version; uint32_t w, h, bpp; Surface *primary; } DDraw;
typedef struct { uint32_t refs; } Clipper;

static uint32_t vt_dd1, vt_dd2, vt_s1, vt_s2, vt_s3, vt_pal, vt_clip;
static Surface *g_primary;

static const uint8_t IID_DD[8] = {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60};
static const uint8_t IID_DD2[8] = {0xa2, 0xde, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56};
static const uint8_t IID_S2[8] = {0x94, 0x41, 0xa8, 0x23, 0x03, 0xc1, 0x0e, 0x27};
static const uint8_t IID_S3[8] = {0xa1, 0xd5, 0x00, 0xaa, 0x00, 0xb8, 0xdf, 0xbb};

/* --- общий IUnknown --- */
static uint32_t AddRef(CPU *c) { return ++*(uint32_t *)com_host(ARG(0)); }
static uint32_t Release(CPU *c) { uint32_t *r = com_host(ARG(0)); return *r ? --*r : 0; }
static uint32_t Unsupported(CPU *c) { (void)c; return 0x80004001u; }     /* E_NOTIMPL */
static uint32_t Ok(CPU *c) { (void)c; return 0; }

/* --- палитра --- */
static uint32_t Pal_SetEntries(CPU *c) {
    Palette *p = THIS_HOST(Palette);
    uint32_t start = ARG(2), n = ARG(3), src = ARG(4);
    for (uint32_t i = 0; i < n && start + i < 256; i++)
        for (int k = 0; k < 4; k++) p->rgbx[(start + i) * 4 + k] = MEM8(src + 4 * i + (uint32_t)k);
    return 0;
}
static uint32_t Pal_GetEntries(CPU *c) {
    Palette *p = THIS_HOST(Palette);
    uint32_t start = ARG(2), n = ARG(3), dst = ARG(4);
    for (uint32_t i = 0; i < n && start + i < 256; i++) mem_write_block(dst + 4 * i, &p->rgbx[(start + i) * 4], 4);
    return 0;
}
static uint32_t Pal_QI(CPU *c) { WMEM32(ARG(2), ARG(0)); THIS_HOST(Palette)->refs++; return 0; }
static const Method m_pal[] = {
    {"QueryInterface", Pal_QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1},
    {"GetCaps", Ok, 2}, {"GetEntries", Pal_GetEntries, 5}, {"Initialize", Ok, 4}, {"SetEntries", Pal_SetEntries, 5},
};

/* --- клиппер --- */
static uint32_t Clip_QI(CPU *c) { WMEM32(ARG(2), ARG(0)); return 0; }
static const Method m_clip[] = {
    {"QueryInterface", Clip_QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1},
    {"GetClipList", Unsupported, 4}, {"GetHWnd", Ok, 2}, {"Initialize", Ok, 3}, {"IsClipListChanged", Ok, 2},
    {"SetClipList", Ok, 3}, {"SetHWnd", Ok, 3},
};

/* --- поверхности --- */
static Surface *surface_new(uint32_t w, uint32_t h, uint32_t bpp, uint32_t caps) {
    Surface *s = calloc(1, sizeof *s);
    s->refs = 1; s->w = w; s->h = h; s->bpp = bpp; s->caps = caps;
    s->pitch = (w * bpp / 8 + 3u) & ~3u;
    s->pixels = hostobj_alloc(s->pitch * h);
    return s;
}
static uint32_t surface_obj(Surface *s, int version) {
    uint32_t vt = version == 3 ? vt_s3 : version == 2 ? vt_s2 : vt_s1;
    s->self_obj = com_object(vt, s);
    return s->self_obj;
}

static void fill_pixfmt(uint32_t pf, uint32_t bpp) {
    mem_fill(pf, 0, 32);
    WMEM32(pf, 32);
    if (bpp == 8) { WMEM32(pf + 4, 0x40 | 0x20); WMEM32(pf + 12, 8); }
    else { WMEM32(pf + 4, 0x40); WMEM32(pf + 12, bpp);
           if (bpp == 16) { WMEM32(pf + 16, 0xf800); WMEM32(pf + 20, 0x07e0); WMEM32(pf + 24, 0x001f); }
           else { WMEM32(pf + 16, 0xff0000); WMEM32(pf + 20, 0x00ff00); WMEM32(pf + 24, 0x0000ff); } }
}
static void fill_desc(uint32_t d, Surface *s, int with_ptr) {
    uint32_t size = MEM32(d) ? MEM32(d) : 0x6c;
    mem_fill(d, 0, size);
    WMEM32(d, size);
    WMEM32(d + 4, 1 | 2 | 4 | 8 | 0x1000 | (with_ptr ? 0x800 : 0));
    WMEM32(d + 8, s->h); WMEM32(d + 12, s->w); WMEM32(d + 16, s->pitch);
    if (with_ptr) WMEM32(d + 0x24, s->pixels);
    fill_pixfmt(d + 0x48, s->bpp);
    WMEM32(d + 0x68, s->caps);
}

static void present(Surface *s) {
    uint32_t bytes = s->pitch * s->h;
    uint8_t *tmp = malloc(bytes);
    mem_read_block(s->pixels, tmp, bytes);
    if (s->bpp == 8) {
        static const uint8_t gray[256 * 4];
        plat_present8(tmp, (int)s->pitch, (int)s->w, (int)s->h, s->pal ? s->pal->rgbx : (g_primary && g_primary->pal ? g_primary->pal->rgbx : gray));
    } else if (s->bpp == 16) {
        plat_present16((const uint16_t *)tmp, (int)s->pitch, (int)s->w, (int)s->h);
    }
    free(tmp);
    plat_frame_done();
}

static uint32_t S_QI(CPU *c) {
    Surface *s = THIS_HOST(Surface);
    uint32_t iid = ARG(1), out = ARG(2);
    int v = 0;
    if (MEM32(iid) == 0x6c14db81u) v = 1;
    else if (guid_eq(iid, 0x57805885u, 0x6eec, 0x11cf, IID_S2)) v = 2;
    else if (guid_eq(iid, 0xda044e00u, 0x69b2, 0x11d0, IID_S3)) v = 3;
    if (!v) { WMEM32(out, 0); return 0x80004002u; }
    s->refs++;
    uint32_t vt = v == 3 ? vt_s3 : v == 2 ? vt_s2 : vt_s1;
    WMEM32(out, com_object(vt, s));
    return 0;
}
static uint32_t S_Lock(CPU *c) { fill_desc(ARG(2), THIS_HOST(Surface), 1); return 0; }
static uint32_t S_Unlock(CPU *c) { (void)c; return 0; }
static uint32_t S_GetSurfaceDesc(CPU *c) { fill_desc(ARG(1), THIS_HOST(Surface), 0); return 0; }
static uint32_t S_GetPixelFormat(CPU *c) { fill_pixfmt(ARG(1), THIS_HOST(Surface)->bpp); return 0; }
static uint32_t S_GetCaps(CPU *c) { WMEM32(ARG(1), THIS_HOST(Surface)->caps); return 0; }
static uint32_t S_SetPalette(CPU *c) { THIS_HOST(Surface)->pal = ARG(1) ? com_host(ARG(1)) : NULL; return 0; }
static uint32_t S_GetPalette(CPU *c) { (void)c; return 0x88760083u; }   /* DDERR_NOPALETTEATTACHED */
static uint32_t S_GetAttachedSurface(CPU *c) {
    Surface *s = THIS_HOST(Surface);
    if (!s->back) { WMEM32(ARG(2), 0); return 0x887600ffu; }   /* DDERR_NOTFOUND */
    s->back->refs++;
    WMEM32(ARG(2), s->back_obj);
    return 0;
}
static uint32_t S_Flip(CPU *c) {
    Surface *s = THIS_HOST(Surface);
    if (s->back) { uint32_t t = s->pixels; s->pixels = s->back->pixels; s->back->pixels = t; }
    present(s);
    return 0;
}
static uint32_t S_Blt(CPU *c) {
    /* Blt(this, dstRect, src, srcRect, flags, fx). Поддержано: копирование без масштаба и DDBLT_COLORFILL (0x400). */
    Surface *d = THIS_HOST(Surface);
    uint32_t drect = ARG(1), srcobj = ARG(2), srect = ARG(3), flags = ARG(4), fx = ARG(5);
    int32_t dx = 0, dy = 0, w = (int32_t)d->w, h = (int32_t)d->h;
    if (drect) { dx = (int32_t)MEM32(drect); dy = (int32_t)MEM32(drect + 4); w = (int32_t)MEM32(drect + 8) - dx; h = (int32_t)MEM32(drect + 12) - dy; }
    uint32_t bpp = d->bpp / 8;
    if (flags & 0x400) {
        uint32_t color = MEM32(fx + 0x50);                       /* DDBLTFX.dwFillColor */
        for (int32_t y = 0; y < h; y++)
            for (int32_t x = 0; x < w; x++) {
                uint32_t a = d->pixels + (uint32_t)(dy + y) * d->pitch + (uint32_t)(dx + x) * bpp;
                if (bpp == 1) WMEM8(a, (uint8_t)color); else if (bpp == 2) WMEM16(a, (uint16_t)color); else WMEM32(a, color);
            }
    } else if (srcobj) {
        Surface *s = com_host(srcobj);
        int32_t sx = 0, sy = 0;
        if (srect) { sx = (int32_t)MEM32(srect); sy = (int32_t)MEM32(srect + 4); }
        uint8_t row[4096];
        for (int32_t y = 0; y < h; y++) {
            uint32_t n = (uint32_t)w * bpp;
            mem_read_block(s->pixels + (uint32_t)(sy + y) * s->pitch + (uint32_t)sx * bpp, row, n);
            mem_write_block(d->pixels + (uint32_t)(dy + y) * d->pitch + (uint32_t)dx * bpp, row, n);
        }
    }
    if (d == g_primary) present(d);
    return 0;
}
static uint32_t S_BltFast(CPU *c) {
    /* BltFast(this, x, y, src, srcRect, trans) → Blt с прямоугольником назначения. */
    Surface *d = THIS_HOST(Surface), *s = com_host(ARG(3));
    uint32_t sr = ARG(4);
    int32_t sx = sr ? (int32_t)MEM32(sr) : 0, sy = sr ? (int32_t)MEM32(sr + 4) : 0;
    int32_t w = sr ? (int32_t)MEM32(sr + 8) - sx : (int32_t)s->w, h = sr ? (int32_t)MEM32(sr + 12) - sy : (int32_t)s->h;
    uint32_t bpp = d->bpp / 8;
    uint8_t row[4096];
    for (int32_t y = 0; y < h; y++) {
        mem_read_block(s->pixels + (uint32_t)(sy + y) * s->pitch + (uint32_t)sx * bpp, row, (uint32_t)w * bpp);
        mem_write_block(d->pixels + (ARG(2) + (uint32_t)y) * d->pitch + ARG(1) * bpp, row, (uint32_t)w * bpp);
    }
    if (d == g_primary) present(d);
    return 0;
}
static uint32_t S_GetDC(CPU *c) { WMEM32(ARG(1), 0x00010200u); return 0; }
static uint32_t S_IsLost(CPU *c) { (void)c; return 0; }

#define SURF_METHODS \
    {"QueryInterface", S_QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1}, \
    {"AddAttachedSurface", Ok, 2}, {"AddOverlayDirtyRect", Ok, 2}, {"Blt", S_Blt, 6}, {"BltBatch", Unsupported, 4}, \
    {"BltFast", S_BltFast, 6}, {"DeleteAttachedSurface", Ok, 3}, {"EnumAttachedSurfaces", Ok, 3}, \
    {"EnumOverlayZOrders", Ok, 4}, {"Flip", S_Flip, 3}, {"GetAttachedSurface", S_GetAttachedSurface, 3}, \
    {"GetBltStatus", Ok, 2}, {"GetCaps", S_GetCaps, 2}, {"GetClipper", Unsupported, 2}, {"GetColorKey", Unsupported, 3}, \
    {"GetDC", S_GetDC, 2}, {"GetFlipStatus", Ok, 2}, {"GetOverlayPosition", Unsupported, 3}, \
    {"GetPalette", S_GetPalette, 2}, {"GetPixelFormat", S_GetPixelFormat, 2}, {"GetSurfaceDesc", S_GetSurfaceDesc, 2}, \
    {"Initialize", Ok, 3}, {"IsLost", S_IsLost, 1}, {"Lock", S_Lock, 5}, {"ReleaseDC", Ok, 2}, {"Restore", Ok, 1}, \
    {"SetClipper", Ok, 2}, {"SetColorKey", Ok, 3}, {"SetOverlayPosition", Ok, 3}, {"SetPalette", S_SetPalette, 2}, \
    {"Unlock", S_Unlock, 2}, {"UpdateOverlay", Ok, 6}, {"UpdateOverlayDisplay", Ok, 2}, {"UpdateOverlayZOrder", Ok, 3}
static const Method m_s1[] = { SURF_METHODS };
static const Method m_s2[] = { SURF_METHODS, {"GetDDInterface", Unsupported, 2}, {"PageLock", Ok, 2}, {"PageUnlock", Ok, 2} };
static const Method m_s3[] = { SURF_METHODS, {"GetDDInterface", Unsupported, 2}, {"PageLock", Ok, 2}, {"PageUnlock", Ok, 2}, {"SetSurfaceDesc", Unsupported, 3} };

/* --- IDirectDraw / IDirectDraw2 --- */
static uint32_t DD_QI(CPU *c) {
    DDraw *d = THIS_HOST(DDraw);
    uint32_t iid = ARG(1), out = ARG(2);
    if (guid_eq(iid, 0x6c14db80u, 0xa733, 0x11ce, IID_DD)) { d->refs++; WMEM32(out, com_object(vt_dd1, d)); return 0; }
    if (guid_eq(iid, 0xb3a6f3e0u, 0x2b43, 0x11cf, IID_DD2)) { d->refs++; WMEM32(out, com_object(vt_dd2, d)); return 0; }
    WMEM32(out, 0);
    fprintf(stderr, "[ddraw] QI %08x -> E_NOINTERFACE\n", MEM32(iid));
    return 0x80004002u;
}
static uint32_t DD_SetCooperativeLevel(CPU *c) { (void)c; return 0; }
static uint32_t DD_SetDisplayMode(CPU *c) { DDraw *d = THIS_HOST(DDraw); d->w = ARG(1); d->h = ARG(2); d->bpp = ARG(3); return 0; }
static uint32_t DD_GetDisplayMode(CPU *c) {
    DDraw *d = THIS_HOST(DDraw);
    Surface tmp = { .w = d->w ? d->w : 640, .h = d->h ? d->h : 480, .bpp = d->bpp ? d->bpp : 8 };
    tmp.pitch = tmp.w * tmp.bpp / 8;
    fill_desc(ARG(1), &tmp, 0);
    return 0;
}
static uint32_t DD_CreateSurface(CPU *c) {
    DDraw *d = THIS_HOST(DDraw);
    uint32_t desc = ARG(1), out = ARG(2);
    uint32_t flags = MEM32(desc + 4), caps = MEM32(desc + 0x68);
    uint32_t bpp = (flags & 0x1000) ? MEM32(desc + 0x54) : (d->bpp ? d->bpp : 8);
    if (caps & 0x200) {                                    /* первичная */
        Surface *s = surface_new(d->w ? d->w : 640, d->h ? d->h : 480, d->bpp ? d->bpp : 8, caps);
        if ((flags & 0x20) && MEM32(desc + 0x14) >= 1) {
            s->back = surface_new(s->w, s->h, s->bpp, 0x4 | 0x10);
            s->back_obj = surface_obj(s->back, 1);
        }
        g_primary = s;
        d->primary = s;
        WMEM32(out, surface_obj(s, 1));
        return 0;
    }
    uint32_t w = MEM32(desc + 12), h = MEM32(desc + 8);
    WMEM32(out, surface_obj(surface_new(w, h, bpp, caps), 1));
    return 0;
}
static uint32_t DD_CreatePalette(CPU *c) {
    Palette *p = calloc(1, sizeof *p);
    p->refs = 1;
    uint32_t src = ARG(2);
    if (src) mem_read_block(src, p->rgbx, 256 * 4);
    WMEM32(ARG(3), com_object(vt_pal, p));
    return 0;
}
static uint32_t DD_CreateClipper(CPU *c) {
    Clipper *k = calloc(1, sizeof *k); k->refs = 1;
    WMEM32(ARG(2), com_object(vt_clip, k));
    return 0;
}
static uint32_t DD_GetCaps(CPU *c) {
    uint32_t caps[2] = {ARG(1), ARG(2)};
    for (int i = 0; i < 2; i++) {
        uint32_t p = caps[i];
        if (!p) continue;
        uint32_t size = MEM32(p) ? MEM32(p) : 0x17c;
        mem_fill(p, 0, size);
        WMEM32(p, size);
        WMEM32(p + 4, 0x40u | 0x04000000u | 0x02000000u);
        WMEM32(p + 0x18, 4);
        WMEM32(p + 0x3c, 8u << 20);
        WMEM32(p + 0x40, 8u << 20);
    }
    return 0;
}
static uint32_t DD_EnumDisplayModes(CPU *c) {
    uint32_t ctx = ARG(3), cb = ARG(4);
    static const uint32_t bpps[] = {8, 16};
    for (int i = 0; i < 2; i++) {
        Surface tmp = { .w = 640, .h = 480, .bpp = bpps[i], .pitch = 640 * bpps[i] / 8 };
        uint32_t d = hostobj_alloc(0x6c);
        WMEM32(d, 0x6c);
        fill_desc(d, &tmp, 0);
        uint32_t args[2] = {d, ctx};
        if (guest_call(c, cb, 2, args, 0) == 0) break;     /* DDENUMRET_CANCEL */
    }
    return 0;
}
static uint32_t DD_WaitForVerticalBlank(CPU *c) { (void)c; return 0; }
static uint32_t DD_GetAvailableVidMem(CPU *c) { if (ARG(2)) WMEM32(ARG(2), 8u << 20); if (ARG(3)) WMEM32(ARG(3), 8u << 20); return 0; }

#define DD_METHODS(SDM_ARGS) \
    {"QueryInterface", DD_QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1}, \
    {"Compact", Ok, 1}, {"CreateClipper", DD_CreateClipper, 4}, {"CreatePalette", DD_CreatePalette, 5}, \
    {"CreateSurface", DD_CreateSurface, 4}, {"DuplicateSurface", Unsupported, 3}, {"EnumDisplayModes", DD_EnumDisplayModes, 5}, \
    {"EnumSurfaces", Unsupported, 5}, {"FlipToGDISurface", Ok, 1}, {"GetCaps", DD_GetCaps, 3}, \
    {"GetDisplayMode", DD_GetDisplayMode, 2}, {"GetFourCCCodes", Unsupported, 3}, {"GetGDISurface", Unsupported, 2}, \
    {"GetMonitorFrequency", Unsupported, 2}, {"GetScanLine", Unsupported, 2}, {"GetVerticalBlankStatus", Ok, 2}, \
    {"Initialize", Ok, 2}, {"RestoreDisplayMode", Ok, 1}, {"SetCooperativeLevel", DD_SetCooperativeLevel, 3}, \
    {"SetDisplayMode", DD_SetDisplayMode, SDM_ARGS}, {"WaitForVerticalBlank", DD_WaitForVerticalBlank, 3}
static const Method m_dd1[] = { DD_METHODS(4) };
static const Method m_dd2[] = { DD_METHODS(6), {"GetAvailableVidMem", DD_GetAvailableVidMem, 4} };

static void init_vtables(void) {
    if (vt_dd1) return;
    vt_dd1 = com_vtable("IDirectDraw", m_dd1, sizeof m_dd1 / sizeof m_dd1[0]);
    vt_dd2 = com_vtable("IDirectDraw2", m_dd2, sizeof m_dd2 / sizeof m_dd2[0]);
    vt_s1 = com_vtable("IDirectDrawSurface", m_s1, sizeof m_s1 / sizeof m_s1[0]);
    vt_s2 = com_vtable("IDirectDrawSurface2", m_s2, sizeof m_s2 / sizeof m_s2[0]);
    vt_s3 = com_vtable("IDirectDrawSurface3", m_s3, sizeof m_s3 / sizeof m_s3[0]);
    vt_pal = com_vtable("IDirectDrawPalette", m_pal, sizeof m_pal / sizeof m_pal[0]);
    vt_clip = com_vtable("IDirectDrawClipper", m_clip, sizeof m_clip / sizeof m_clip[0]);
}

uint32_t ddraw_create(int version) {
    init_vtables();
    DDraw *d = calloc(1, sizeof *d);
    d->refs = 1; d->version = version;
    return com_object(version == 2 ? vt_dd2 : vt_dd1, d);
}

static uint32_t DirectDrawCreate_(CPU *c) { WMEM32(ARG(1), ddraw_create(1)); return 0; }
static uint32_t DirectDrawEnumerateA_(CPU *c) {
    uint32_t args[4] = {0, hostobj_strdup("Primary Display Driver"), hostobj_strdup("display"), ARG(1)};
    guest_call(c, ARG(0), 4, args, 0);
    return 0;
}
static const ImportDef defs[] = {
    {"DDRAW.dll", "DirectDrawCreate", DirectDrawCreate_, 3, STDCALL},
    {"DDRAW.dll", "DirectDrawEnumerateA", DirectDrawEnumerateA_, 2, STDCALL},
};
void ddraw_register(void) { init_vtables(); imports_register(defs, 2); }
```

Важно: `init_vtables()` вызывается после `mem_init()` (таблицы лежат в гостевой памяти). В `src/main.c` порядок
уже такой: `plat_init → mem_init → kernel32_register → modules_register_all → loader_load`.

- [ ] **Step 5: dinput.c**

`dx/dinput.c`:
```c
#include <stdlib.h>
#include "com.h"
#include "platform.h"

typedef struct { uint32_t refs; int is_mouse; int32_t lastx, lasty; } Device;
typedef struct { uint32_t refs; } DInput;
static uint32_t vt_di, vt_dev;

static uint32_t AddRef(CPU *c) { return ++*(uint32_t *)com_host(ARG(0)); }
static uint32_t Release(CPU *c) { uint32_t *r = com_host(ARG(0)); return *r ? --*r : 0; }
static uint32_t Ok(CPU *c) { (void)c; return 0; }
static uint32_t QI(CPU *c) { WMEM32(ARG(2), ARG(0)); (*(uint32_t *)com_host(ARG(0)))++; return 0; }

static uint32_t Dev_GetDeviceState(CPU *c) {
    Device *d = THIS_HOST(Device);
    uint32_t n = ARG(1), out = ARG(2);
    if (d->is_mouse) {
        int32_t x, y; uint32_t b;
        plat_mouse(&x, &y, &b);
        mem_fill(out, 0, n);
        WMEM32(out, (uint32_t)(x - d->lastx)); WMEM32(out + 4, (uint32_t)(y - d->lasty));
        d->lastx = x; d->lasty = y;
        if (n >= 16) { WMEM8(out + 12, (b & 1) ? 0x80 : 0); WMEM8(out + 13, (b & 2) ? 0x80 : 0); }
    } else {
        mem_write_block(out, plat_keys(), n < 256 ? n : 256);
    }
    return 0;
}
static uint32_t Dev_GetDeviceData(CPU *c) { if (ARG(3)) WMEM32(ARG(3), 0); return 0; }
static const Method m_dev[] = {
    {"QueryInterface", QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1},
    {"GetCapabilities", Ok, 2}, {"EnumObjects", Ok, 4}, {"GetProperty", Ok, 3}, {"SetProperty", Ok, 3},
    {"Acquire", Ok, 1}, {"Unacquire", Ok, 1}, {"GetDeviceState", Dev_GetDeviceState, 3},
    {"GetDeviceData", Dev_GetDeviceData, 5}, {"SetDataFormat", Ok, 2}, {"SetEventNotification", Ok, 2},
    {"SetCooperativeLevel", Ok, 3}, {"GetObjectInfo", Ok, 4}, {"GetDeviceInfo", Ok, 2}, {"RunControlPanel", Ok, 3},
    {"Initialize", Ok, 4},
};
static uint32_t DI_CreateDevice(CPU *c) {
    Device *d = calloc(1, sizeof *d);
    d->refs = 1;
    d->is_mouse = MEM32(ARG(1)) == 0x6f1d2b60u;
    WMEM32(ARG(2), com_object(vt_dev, d));
    return 0;
}
static const Method m_di[] = {
    {"QueryInterface", QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1},
    {"CreateDevice", DI_CreateDevice, 4}, {"EnumDevices", Ok, 5}, {"GetDeviceStatus", Ok, 2},
    {"RunControlPanel", Ok, 3}, {"Initialize", Ok, 3},
};
static uint32_t DirectInputCreateA_(CPU *c) {
    if (!vt_di) { vt_di = com_vtable("IDirectInputA", m_di, 8); vt_dev = com_vtable("IDirectInputDeviceA", m_dev, 18); }
    DInput *di = calloc(1, sizeof *di); di->refs = 1;
    WMEM32(ARG(2), com_object(vt_di, di));
    return 0;
}
static const ImportDef defs[] = { {"DINPUT.dll", "DirectInputCreateA", DirectInputCreateA_, 4, STDCALL} };
void dinput_register(void) { imports_register(defs, 1); }
```

- [ ] **Step 6: Связать модули, убрать заглушку, тесты**

`win32/misc.c`: удалить блок `#ifndef HAVE_DX ... #endif`.

`src/modules.c`:
```c
void user32_register(void);
void misc_register(void);
void ddraw_register(void);
void dinput_register(void);
void mss32_register(void);
void modules_register_all(void) {
    user32_register();
    misc_register();
    ddraw_register();
    dinput_register();
    mss32_register();
}
```

Добавить в `CMakeLists.txt`:
```cmake
target_sources(rt PRIVATE dx/com.c dx/ddraw.c dx/dinput.c dx/dmusic.c audio/mss32.c)
target_include_directories(rt PUBLIC dx)
add_executable(test_ddraw tests/c/test_ddraw.c)
target_link_libraries(test_ddraw rt gen rt plat_null)
add_test(NAME ddraw COMMAND test_ddraw)
```

`tests/boot/test_boot.sh`: ожидаемая остановка теперь — `unimplemented: KERNEL32!CreateFileA` (файлы ещё не реализованы)
или `ReadFile`; заменить последнюю проверку на `grep -qE "unimplemented: KERNEL32!(CreateFileA|ReadFile|GetDriveTypeA|GetLogicalDriveStringsA)"`.

Run:
```bash
cmake -S . -B build/cmake >/dev/null && cmake --build build/cmake -j 2>&1 | grep -E ' error'; (cd build/cmake && ctest --output-on-failure)
tests/boot/test_boot.sh
```
Expected: все ctest Passed; boot PASS: запуск прошёл проверку DirectX и пробник видеорежимов и остановился на файлах.
Если остановка на `MessageBox` про DirectX — включить `--trace-imports`, найти, какой QI вернул `E_NOINTERFACE`
(`[ddraw] QI ...` в логе) и сверить с шагами проверки версии в спецификации.

- [ ] **Step 7: Commit**

```bash
git add dx audio/mss32.c win32/misc.c src/modules.c src/main.c tests/c/test_ddraw.c CMakeLists.txt tests/boot/test_boot.sh
git commit -m "Add COM, DirectDraw, DirectInput, DirectMusic and Miles stubs"
```

---

### Task 12: Файлы, пути и CD

**Files:**
- Create: `win32/files.c`, `win32/paths.h`, `win32/paths.c`, `tests/c/test_paths.c`
- Modify: `win32/kernel32.c` (убрать временный `CloseHandle`), `src/modules.c`, `CMakeLists.txt`

**Interfaces:**
- Produces:
  - `paths.h`: `int path_guest_to_host(const char *guest, char *host, size_t cap);` — 0 при успехе;
    правила: относительный путь → от текущей гостевой папки (по умолчанию `C:\TANKTICS\`); `C:\TANKTICS\…` → `g_game_dir/…`;
    `D:\…` → `g_cd_dir/…`; `\` → `/`; каждый компонент ищется без учёта регистра (если не найден — остаётся как есть,
    чтобы `CREATE_ALWAYS` мог создать файл). `void path_set_cwd(const char *guest); const char *path_cwd(void);`
  - `files.c`: `void files_register(void);` — `CreateFileA` (7), `ReadFile` (5), `WriteFile` (5), `SetFilePointer` (4),
    `SetEndOfFile` (1), `FlushFileBuffers` (1), `CloseHandle` (1), `GetFileType` перекрывать не нужно (уже в kernel32 через `handle_kind`),
    `FindFirstFileA` (2), `FindNextFileA` (2), `FindClose` (1), `GetFullPathNameA` (4), `GetCurrentDirectoryA` (2),
    `SetCurrentDirectoryA` (1), `GetTempPathA` (2), `GetDiskFreeSpaceA` (5), `DeleteFileA` (1),
    `GetLogicalDriveStringsA` (2), `GetDriveTypeA` (1).

- [ ] **Step 1: Тест перевода путей**

`tests/c/test_paths.c`:
```c
#include <string.h>
#include "paths.h"
#include "test.h"

const char *g_game_dir, *g_cd_dir;

int main(int argc, char **argv) {
    if (argc < 3) return 77;
    g_game_dir = argv[1]; g_cd_dir = argv[2];
    char h[1024];
    CHECK(path_guest_to_host("data\\tankdata.bin", h, sizeof h) == 0);
    CHECK(strstr(h, "/data/tankdata.bin") != NULL);
    CHECK(path_guest_to_host("D:\\tanktics.ico", h, sizeof h) == 0);
    CHECK(strstr(h, "TANKTICS.ICO") != NULL);                   /* регистр взят с диска */
    CHECK(path_guest_to_host("C:\\TANKTICS\\DATA\\TANKDATA.BIN", h, sizeof h) == 0);
    CHECK(strstr(h, "/data/tankdata.bin") != NULL);
    TEST_MAIN_END;
}
```

- [ ] **Step 2: paths.c**

`win32/paths.h`:
```c
#pragma once
#include <stddef.h>
extern const char *g_game_dir, *g_cd_dir;
int path_guest_to_host(const char *guest, char *host, size_t cap);
void path_set_cwd(const char *guest);
const char *path_cwd(void);
```

`win32/paths.c`:
```c
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "paths.h"

static char cwd[260] = "C:\\TANKTICS\\";

void path_set_cwd(const char *g) {
    snprintf(cwd, sizeof cwd, "%s%s", g, (g[0] && g[strlen(g) - 1] != '\\') ? "\\" : "");
}
const char *path_cwd(void) { return cwd; }

static void append_component(char *host, size_t cap, const char *comp) {
    DIR *d = opendir(host);
    const char *name = comp;
    struct dirent *e;
    if (d) {
        while ((e = readdir(d))) if (!strcasecmp(e->d_name, comp)) { name = e->d_name; break; }
    }
    size_t n = strlen(host);
    snprintf(host + n, cap - n, "/%s", name);
    if (d) closedir(d);
}

int path_guest_to_host(const char *guest, char *host, size_t cap) {
    char full[520];
    if (guest[0] && guest[1] == ':') snprintf(full, sizeof full, "%s", guest);
    else if (guest[0] == '\\') snprintf(full, sizeof full, "%c:%s", cwd[0], guest);
    else snprintf(full, sizeof full, "%s%s", cwd, guest);
    const char *rest;
    if (toupper((unsigned char)full[0]) == 'D') { snprintf(host, cap, "%s", g_cd_dir); rest = full + 2; }
    else if (!strncasecmp(full, "C:\\TANKTICS", 11)) { snprintf(host, cap, "%s", g_game_dir); rest = full + 11; }
    else return -1;
    char comp[260];
    while (*rest) {
        while (*rest == '\\' || *rest == '/') rest++;
        size_t k = 0;
        while (*rest && *rest != '\\' && *rest != '/' && k < sizeof comp - 1) comp[k++] = *rest++;
        comp[k] = 0;
        if (!k || !strcmp(comp, ".")) continue;
        if (!strcmp(comp, "..")) { char *s = strrchr(host, '/'); if (s) *s = 0; continue; }
        append_component(host, cap, comp);
    }
    return 0;
}
```

- [ ] **Step 3: files.c**

`win32/files.c`:
```c
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "recomp.h"
#include "imports.h"
#include "handles.h"
#include "paths.h"

extern uint32_t k32_last_error;
typedef struct { int fd; } File;

static void gstr(uint32_t a, char *buf, size_t cap) {
    uint32_t n = mem_strlen(a);
    if (n >= cap) n = (uint32_t)cap - 1;
    mem_read_block(a, buf, n);
    buf[n] = 0;
}

static uint32_t CreateFileA_(CPU *c) {
    char g[260], h[1024];
    gstr(ARG(0), g, sizeof g);
    uint32_t access = ARG(1), disp = ARG(4);
    if (path_guest_to_host(g, h, sizeof h)) { k32_last_error = 3; return 0xffffffffu; }   /* ERROR_PATH_NOT_FOUND */
    int fl = (access & 0x40000000u) ? ((access & 0x80000000u) ? O_RDWR : O_WRONLY) : O_RDONLY;
    if (disp == 1) fl |= O_CREAT | O_EXCL;          /* CREATE_NEW */
    else if (disp == 2) fl |= O_CREAT | O_TRUNC;    /* CREATE_ALWAYS */
    else if (disp == 4) fl |= O_CREAT;              /* OPEN_ALWAYS */
    else if (disp == 5) fl |= O_TRUNC;              /* TRUNCATE_EXISTING */
    int fd = open(h, fl, 0644);
    if (fd < 0) { k32_last_error = 2; fprintf(stderr, "[file] open %s (%s) failed\n", g, h); return 0xffffffffu; }
    File *f = malloc(sizeof *f); f->fd = fd;
    return handle_new(H_FILE, f);
}
static uint32_t ReadFile_(CPU *c) {
    File *f = handle_get(ARG(0), H_FILE);
    if (!f) { k32_last_error = 6; return 0; }
    uint32_t buf = ARG(1), n = ARG(2), done = 0;
    char tmp[65536];
    while (done < n) {
        uint32_t chunk = n - done < sizeof tmp ? n - done : (uint32_t)sizeof tmp;
        ssize_t r = read(f->fd, tmp, chunk);
        if (r <= 0) break;
        mem_write_block(buf + done, tmp, (uint32_t)r);
        done += (uint32_t)r;
    }
    if (ARG(3)) WMEM32(ARG(3), done);
    return 1;
}
static uint32_t WriteFile_(CPU *c) {
    File *f = handle_get(ARG(0), H_FILE);
    if (!f) { if (ARG(3)) WMEM32(ARG(3), ARG(2)); return 1; }       /* stdout/stderr гостя — проглотить */
    char *tmp = malloc(ARG(2) ? ARG(2) : 1);
    mem_read_block(ARG(1), tmp, ARG(2));
    ssize_t w = write(f->fd, tmp, ARG(2));
    free(tmp);
    if (ARG(3)) WMEM32(ARG(3), w < 0 ? 0u : (uint32_t)w);
    return w >= 0;
}
static uint32_t SetFilePointer_(CPU *c) {
    File *f = handle_get(ARG(0), H_FILE);
    if (!f) { k32_last_error = 6; return 0xffffffffu; }
    off_t off = (off_t)(int32_t)ARG(1);
    if (ARG(2)) off = (off_t)(((uint64_t)MEM32(ARG(2)) << 32) | ARG(1));
    off_t r = lseek(f->fd, off, ARG(3) == 0 ? SEEK_SET : ARG(3) == 1 ? SEEK_CUR : SEEK_END);
    if (r < 0) { k32_last_error = 131; return 0xffffffffu; }
    if (ARG(2)) WMEM32(ARG(2), (uint32_t)((uint64_t)r >> 32));
    return (uint32_t)r;
}
static uint32_t SetEndOfFile_(CPU *c) { File *f = handle_get(ARG(0), H_FILE); return f && ftruncate(f->fd, lseek(f->fd, 0, SEEK_CUR)) == 0; }
static uint32_t FlushFileBuffers_(CPU *c) { (void)c; return 1; }
static uint32_t CloseHandle_(CPU *c) {
    File *f = handle_get(ARG(0), H_FILE);
    if (f) { close(f->fd); free(f); }
    handle_close(ARG(0));
    return 1;
}
static uint32_t FindFirstFileA_(CPU *c) { (void)c; k32_last_error = 2; return 0xffffffffu; }
static uint32_t FindNextFileA_(CPU *c) { (void)c; k32_last_error = 18; return 0; }
static uint32_t FindClose_(CPU *c) { (void)c; return 1; }
static uint32_t GetFullPathNameA_(CPU *c) {
    char g[260], full[520];
    gstr(ARG(0), g, sizeof g);
    if (g[0] && g[1] == ':') snprintf(full, sizeof full, "%s", g);
    else snprintf(full, sizeof full, "%s%s", path_cwd(), g);
    uint32_t n = (uint32_t)strlen(full);
    if (n + 1 > ARG(1)) return n + 1;
    mem_write_block(ARG(2), full, n + 1);
    if (ARG(3)) { char *s = strrchr(full, '\\'); WMEM32(ARG(3), ARG(2) + (uint32_t)(s ? s + 1 - full : 0)); }
    return n;
}
static uint32_t GetCurrentDirectoryA_(CPU *c) {
    const char *d = path_cwd();
    uint32_t n = (uint32_t)strlen(d) - 1;                  /* без завершающего '\' */
    if (n + 1 > ARG(0)) return n + 1;
    mem_write_block(ARG(1), d, n);
    WMEM8(ARG(1) + n, 0);
    return n;
}
static uint32_t SetCurrentDirectoryA_(CPU *c) { char g[260]; gstr(ARG(0), g, sizeof g); path_set_cwd(g); return 1; }
static uint32_t GetTempPathA_(CPU *c) { const char *t = "C:\\TANKTICS\\"; mem_write_block(ARG(1), t, 13); return 12; }
static uint32_t GetDiskFreeSpaceA_(CPU *c) {
    if (ARG(1)) WMEM32(ARG(1), 8); if (ARG(2)) WMEM32(ARG(2), 512);
    if (ARG(3)) WMEM32(ARG(3), 200000); if (ARG(4)) WMEM32(ARG(4), 400000);
    return 1;
}
static uint32_t DeleteFileA_(CPU *c) { char g[260], h[1024]; gstr(ARG(0), g, sizeof g); return path_guest_to_host(g, h, sizeof h) == 0 && unlink(h) == 0; }
static uint32_t GetLogicalDriveStringsA_(CPU *c) {
    static const char s[] = "C:\\\0D:\\\0";                /* + завершающий ноль строки = двойной ноль */
    if (ARG(0) < sizeof s) return sizeof s;
    mem_write_block(ARG(1), s, sizeof s);
    return sizeof s - 1;
}
static uint32_t GetDriveTypeA_(CPU *c) {
    char g[8] = {0};
    if (ARG(0)) gstr(ARG(0), g, sizeof g);
    char d = (char)(g[0] & ~32);
    return d == 'D' ? 5u : d == 'C' ? 3u : 1u;             /* CDROM, FIXED, NO_ROOT_DIR */
}

static const ImportDef defs[] = {
    {"KERNEL32.dll", "CreateFileA", CreateFileA_, 7, STDCALL},
    {"KERNEL32.dll", "ReadFile", ReadFile_, 5, STDCALL},
    {"KERNEL32.dll", "WriteFile", WriteFile_, 5, STDCALL},
    {"KERNEL32.dll", "SetFilePointer", SetFilePointer_, 4, STDCALL},
    {"KERNEL32.dll", "SetEndOfFile", SetEndOfFile_, 1, STDCALL},
    {"KERNEL32.dll", "FlushFileBuffers", FlushFileBuffers_, 1, STDCALL},
    {"KERNEL32.dll", "CloseHandle", CloseHandle_, 1, STDCALL},
    {"KERNEL32.dll", "FindFirstFileA", FindFirstFileA_, 2, STDCALL},
    {"KERNEL32.dll", "FindNextFileA", FindNextFileA_, 2, STDCALL},
    {"KERNEL32.dll", "FindClose", FindClose_, 1, STDCALL},
    {"KERNEL32.dll", "GetFullPathNameA", GetFullPathNameA_, 4, STDCALL},
    {"KERNEL32.dll", "GetCurrentDirectoryA", GetCurrentDirectoryA_, 2, STDCALL},
    {"KERNEL32.dll", "SetCurrentDirectoryA", SetCurrentDirectoryA_, 1, STDCALL},
    {"KERNEL32.dll", "GetTempPathA", GetTempPathA_, 2, STDCALL},
    {"KERNEL32.dll", "GetDiskFreeSpaceA", GetDiskFreeSpaceA_, 5, STDCALL},
    {"KERNEL32.dll", "DeleteFileA", DeleteFileA_, 1, STDCALL},
    {"KERNEL32.dll", "GetLogicalDriveStringsA", GetLogicalDriveStringsA_, 2, STDCALL},
    {"KERNEL32.dll", "GetDriveTypeA", GetDriveTypeA_, 1, STDCALL},
};
void files_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }
```

- [ ] **Step 4: Связать, убрать временный CloseHandle, тесты**

`win32/kernel32.c`: удалить запись `{"KERNEL32.dll", "CloseHandle", CloseHandleMutex_, 1, STDCALL}` и функцию `CloseHandleMutex_`.
`src/modules.c`: объявить `void files_register(void);` и вызвать первым в `modules_register_all`.

Добавить в `CMakeLists.txt`:
```cmake
target_sources(rt PRIVATE win32/files.c win32/paths.c)
add_executable(test_paths tests/c/test_paths.c win32/paths.c)
target_include_directories(test_paths PRIVATE win32 tests/c)
add_test(NAME paths COMMAND test_paths ${CMAKE_SOURCE_DIR}/original/game ${CMAKE_SOURCE_DIR}/original/cd)
```

`tests/boot/test_boot.sh`: теперь ожидается, что запуск дошёл до первого кадра или до неизвестного места после загрузки
данных. Заменить последнюю проверку на:
```sh
echo "$OUT" | grep -q "\[file\] open .*tankdata" && { echo "FAIL: tankdata.bin not found"; exit 1; }
echo "$OUT" | grep -qE "unimplemented|FATAL" && { echo "STOP (expected while bringing up): see log"; exit 0; }
echo "PASS"; exit 0
```

Run:
```bash
cmake -S . -B build/cmake >/dev/null && cmake --build build/cmake -j 2>&1 | grep -E ' error'; (cd build/cmake && ctest --output-on-failure)
tests/boot/test_boot.sh
```
Expected: все ctest Passed; в логе загрузки нет `[file] open ... tankdata ... failed`; проверка CD прошла (нет
`MessageBoxW` с текстом про диск).

- [ ] **Step 5: Commit**

```bash
git add win32/files.c win32/paths.h win32/paths.c win32/kernel32.c tests/c/test_paths.c src/modules.c CMakeLists.txt tests/boot/test_boot.sh
git commit -m "Add guest file system, path mapping and CD drive emulation"
```

---

### Task 13: Платформа SDL2: окно, вывод кадра, ввод, скрипт, снимок

**Files:**
- Create: `platform/sdl.c`, `tests/smoke/menu.txt`
- Modify: `CMakeLists.txt`, `src/main.c`

**Interfaces:**
- Consumes: `platform/platform.h`, `msgq_post`, `GUEST_HWND`, `g_script`, `g_headless`.
- Produces: реализация `platform.h` на SDL2. Скрипт: строки `<кадр> move <x> <y>`, `<кадр> down`, `<кадр> up`,
  `<кадр> key <DIK-код>`, `<кадр> dump <путь.bmp>`, `<кадр> quit`. Кадр считается в `plat_frame_done()`.
  Мышь: координаты окна переводятся в логические 640×480 (`SDL_RenderSetLogicalSize`); события → `WM_MOUSEMOVE` (0x200),
  `WM_LBUTTONDOWN/UP` (0x201/0x202), `WM_RBUTTONDOWN/UP` (0x204/0x205), `WM_KEYDOWN/UP` (0x100/0x101) с VK-кодом,
  `SDL_QUIT` → `WM_QUIT` (0x12). Состояние клавиш для DirectInput — массив DIK-кодов.
  В режиме `--headless`: `SDL_VIDEODRIVER=dummy`, программный рендерер, окно не показывается.

- [ ] **Step 1: sdl.c**

`platform/sdl.c`:
```c
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform.h"
#include "msgq.h"

extern const char *g_script;
static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static uint32_t frame;
static int32_t mx = 320, my = 240;
static uint32_t mbuttons;
static uint8_t dik[256];
static uint32_t rgba[640 * 480];

typedef struct { uint32_t frame; char cmd[8]; int a, b; char path[256]; } Step;
static Step steps[256];
static int nsteps, next_step;

static void load_script(void) {
    if (!g_script) return;
    FILE *f = fopen(g_script, "r");
    if (!f) { perror(g_script); exit(2); }
    char line[512];
    while (fgets(line, sizeof line, f) && nsteps < 256) {
        Step *s = &steps[nsteps];
        if (line[0] == '#' || sscanf(line, "%u %7s", &s->frame, s->cmd) != 2) continue;
        if (!strcmp(s->cmd, "move")) sscanf(line, "%*u %*s %d %d", &s->a, &s->b);
        else if (!strcmp(s->cmd, "key")) sscanf(line, "%*u %*s %d", &s->a);
        else if (!strcmp(s->cmd, "dump")) sscanf(line, "%*u %*s %255s", s->path);
        nsteps++;
    }
    fclose(f);
}

static void dump_bmp(const char *path) {
    SDL_Surface *s = SDL_CreateRGBSurfaceFrom(rgba, 640, 480, 32, 640 * 4, 0x00ff0000, 0x0000ff00, 0x000000ff, 0);
    if (SDL_SaveBMP(s, path)) fprintf(stderr, "dump %s: %s\n", path, SDL_GetError());
    else fprintf(stderr, "[script] frame %u dumped to %s\n", frame, path);
    SDL_FreeSurface(s);
}

static void run_script(void) {
    while (next_step < nsteps && steps[next_step].frame <= frame) {
        Step *s = &steps[next_step++];
        uint32_t lp = ((uint32_t)my << 16) | (uint32_t)mx;
        if (!strcmp(s->cmd, "move")) { mx = s->a; my = s->b; msgq_post(GUEST_HWND, 0x200, mbuttons & 1, ((uint32_t)my << 16) | (uint32_t)mx); }
        else if (!strcmp(s->cmd, "down")) { mbuttons |= 1; msgq_post(GUEST_HWND, 0x201, 1, lp); }
        else if (!strcmp(s->cmd, "up")) { mbuttons &= ~1u; msgq_post(GUEST_HWND, 0x202, 0, lp); }
        else if (!strcmp(s->cmd, "key")) { msgq_post(GUEST_HWND, 0x100, (uint32_t)s->a, 0); msgq_post(GUEST_HWND, 0x101, (uint32_t)s->a, 0); }
        else if (!strcmp(s->cmd, "dump")) dump_bmp(s->path);
        else if (!strcmp(s->cmd, "quit")) { fprintf(stderr, "[script] quit at frame %u\n", frame); exit(0); }
    }
}

int plat_init(int headless) {
    if (headless) SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER)) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return -1; }
    win = SDL_CreateWindow("Tanktics", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 960,
                           SDL_WINDOW_RESIZABLE | (headless ? SDL_WINDOW_HIDDEN : 0));
    ren = SDL_CreateRenderer(win, -1, headless ? SDL_RENDERER_SOFTWARE : SDL_RENDERER_ACCELERATED);
    SDL_RenderSetLogicalSize(ren, 640, 480);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 640, 480);
    load_script();
    return 0;
}

static int sdl_to_dik(SDL_Scancode s) {
    switch (s) {
    case SDL_SCANCODE_ESCAPE: return 0x01; case SDL_SCANCODE_RETURN: return 0x1c; case SDL_SCANCODE_SPACE: return 0x39;
    case SDL_SCANCODE_UP: return 0xc8; case SDL_SCANCODE_DOWN: return 0xd0; case SDL_SCANCODE_LEFT: return 0xcb; case SDL_SCANCODE_RIGHT: return 0xcd;
    case SDL_SCANCODE_F8: return 0x42; case SDL_SCANCODE_F9: return 0x43;
    default: return (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) ? "\x1e\x30\x2e\x20\x12\x21\x22\x23\x17\x24\x25\x26\x32\x31\x18\x19\x10\x13\x1f\x14\x16\x2f\x11\x2d\x15\x2c"[s - SDL_SCANCODE_A] : 0;
    }
}
static uint32_t sdl_to_vk(SDL_Keycode k) {
    if (k >= 'a' && k <= 'z') return (uint32_t)(k - 32);
    if (k >= '0' && k <= '9') return (uint32_t)k;
    switch (k) {
    case SDLK_ESCAPE: return 0x1b; case SDLK_RETURN: return 0x0d; case SDLK_SPACE: return 0x20;
    case SDLK_UP: return 0x26; case SDLK_DOWN: return 0x28; case SDLK_LEFT: return 0x25; case SDLK_RIGHT: return 0x27;
    case SDLK_F8: return 0x77; case SDLK_F9: return 0x78; default: return 0;
    }
}

void plat_pump(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        uint32_t lp = ((uint32_t)my << 16) | (uint32_t)mx;
        switch (e.type) {
        case SDL_QUIT: msgq_post(GUEST_HWND, 0x12, 0, 0); break;
        case SDL_MOUSEMOTION: mx = e.motion.x; my = e.motion.y; msgq_post(GUEST_HWND, 0x200, mbuttons, ((uint32_t)my << 16) | (uint32_t)mx); break;
        case SDL_MOUSEBUTTONDOWN:
            if (e.button.button == SDL_BUTTON_LEFT) { mbuttons |= 1; msgq_post(GUEST_HWND, 0x201, 1, lp); }
            else if (e.button.button == SDL_BUTTON_RIGHT) { mbuttons |= 2; msgq_post(GUEST_HWND, 0x204, 2, lp); }
            break;
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT) { mbuttons &= ~1u; msgq_post(GUEST_HWND, 0x202, 0, lp); }
            else if (e.button.button == SDL_BUTTON_RIGHT) { mbuttons &= ~2u; msgq_post(GUEST_HWND, 0x205, 0, lp); }
            break;
        case SDL_KEYDOWN: case SDL_KEYUP: {
            int d = sdl_to_dik(e.key.keysym.scancode);
            if (d) dik[d] = e.type == SDL_KEYDOWN ? 0x80 : 0;
            uint32_t vk = sdl_to_vk(e.key.keysym.sym);
            if (vk) msgq_post(GUEST_HWND, e.type == SDL_KEYDOWN ? 0x100 : 0x101, vk, 0);
            break; }
        }
    }
    run_script();
}

void plat_wait(uint32_t ms) { SDL_WaitEventTimeout(NULL, (int)ms); }
uint32_t plat_ticks(void) { return SDL_GetTicks(); }
void plat_mouse(int32_t *x, int32_t *y, uint32_t *b) { *x = mx; *y = my; *b = mbuttons; }
void plat_warp_mouse(int32_t x, int32_t y) { mx = x; my = y; }
const uint8_t *plat_keys(void) { return dik; }

static void show(void) {
    SDL_UpdateTexture(tex, NULL, rgba, 640 * 4);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
}

void plat_present8(const uint8_t *p, int pitch, int w, int h, const uint8_t *pal) {
    for (int y = 0; y < h && y < 480; y++)
        for (int x = 0; x < w && x < 640; x++) {
            const uint8_t *e = pal + 4 * p[y * pitch + x];
            rgba[y * 640 + x] = 0xff000000u | (uint32_t)e[0] << 16 | (uint32_t)e[1] << 8 | e[2];
        }
    show();
}

void plat_present16(const uint16_t *p, int pitch, int w, int h) {
    for (int y = 0; y < h && y < 480; y++)
        for (int x = 0; x < w && x < 640; x++) {
            uint16_t v = p[y * (pitch / 2) + x];
            rgba[y * 640 + x] = 0xff000000u | (uint32_t)((v >> 11) << 3) << 16 | (uint32_t)(((v >> 5) & 63) << 2) << 8 | (uint32_t)((v & 31) << 3);
        }
    show();
}

void plat_frame_done(void) { frame++; run_script(); }
```

- [ ] **Step 2: CMake и main**

Добавить в `CMakeLists.txt`:
```cmake
find_package(SDL2 REQUIRED)
add_library(plat_sdl STATIC platform/sdl.c)
target_include_directories(plat_sdl PUBLIC platform win32 runtime)
target_link_libraries(plat_sdl PUBLIC SDL2::SDL2)
```
И заменить у `tanktics` `plat_null` на `plat_sdl` (`target_link_libraries(tanktics plat_sdl)` вместо `plat_null`).
Тесты оставить на `plat_null`.

Если `find_package(SDL2)` не находит `sdl2-compat`, передать `-DSDL2_DIR=$(brew --prefix sdl2-compat)/lib/cmake/SDL2`.

`src/main.c`: перед `guest_call(...)` ничего не менять; `plat_init(g_headless)` уже вызывается до `mem_init`.

- [ ] **Step 3: Скрипт дымового теста**

`tests/smoke/menu.txt` (кадры уточняются в задаче 14 по фактическому запуску):
```
# кадр  команда
200 dump build/smoke/frame200.bmp
300 move 320 200
320 dump build/smoke/hover.bmp
340 down
345 up
420 dump build/smoke/after_click.bmp
430 quit
```

Run:
```bash
mkdir -p build/smoke
cmake -S . -B build/cmake >/dev/null && cmake --build build/cmake -j 2>&1 | grep -E ' error'
build/cmake/tanktics --game original/game --cd original/cd --headless --script tests/smoke/menu.txt 2>&1 | tail -20
ls build/smoke
```
Expected: сборка без ошибок. Запуск либо доходит до `[script] quit` и сохраняет BMP, либо останавливается на диагностике —
это вход в задачу 14.

- [ ] **Step 4: Commit**

```bash
git add platform/sdl.c tests/smoke/menu.txt CMakeLists.txt src/main.c
git commit -m "Add SDL2 platform with frame present, input and smoke script"
```

---

### Task 14: Запуск до главного меню и приёмка вехи

**Files:**
- Modify: по результатам диагностики — `tools/recomp/*`, `runtime/*`, `win32/*`, `dx/*`, `runtime/overrides.c` (создать при первой подмене)
- Create: `tests/boot/test_menu.sh`, `docs/bringup-log.md`

**Interfaces:**
- Consumes: всё выше.
- Produces: `tests/boot/test_menu.sh` — дымовой тест вехи; `docs/bringup-log.md` — журнал найденных проблем
  (что упало, причина, исправление, тест), без кода игры.

Это итеративная задача. Цикл одного шага:

- [ ] **Step 1: Запуск с трассировкой**

```bash
build/cmake/tanktics --game original/game --cd original/cd --headless --trace-imports --script tests/smoke/menu.txt > build/smoke/run.log 2>&1; tail -60 build/smoke/run.log
```

- [ ] **Step 2: Классифицировать остановку и исправить**

| Что в логе | Что делать |
|---|---|
| `dispatch: no function at 0x…` | `tools/export.sh && python3 -m tools.recomp gen re/pcode build/gen && cmake --build build/cmake -j`. Если адрес внутри тела другой функции (ExportPcode пишет его в `failed`) — подмена или поддержка второй точки входа в генераторе |
| `unimplemented: DLL!X` | реализовать X по документации Win32/DirectX в соответствующем файле, с C-тестом, если поведение нетривиально |
| `not generated: 0x…: …` | поддержать опкод/размер в `ops.py`, тест в `test_ops.py`, перегенерировать |
| `return address mismatch` | по теневому стеку найти функцию; чаще всего это хвостовой переход, принятый за вызов, или `setjmp/longjmp` CRT. Исправить в генераторе (тест в `test_emit.py`) или подменить `longjmp` |
| `signal 11 … guest 0x0000…` | обращение по нулевому/мусорному указателю: найти по `--trace-imports`, какой импорт вернул неверное значение или не заполнил структуру |
| `[MessageBox…] текст` | гость сообщает об ошибке: найти строку в `re/decomp/functions/*.c`, понять условие, исправить ответ импорта |
| Зависание без вывода | `kill -INT`, затем снять стек хоста `lldb -p <pid>` → `bt`; если гость крутится в цикле ожидания — см. шаг 3 |

Каждое исправление: тест (pytest или ctest), запись в `docs/bringup-log.md`, коммит
`git commit -m "Bring-up: <что исправлено>"`.

- [ ] **Step 3: Флаг выхода из цикла `0x459f60`**

Если гость висит в `WaitMessage` (в трассировке повторяются `USER32!PeekMessageA` / `USER32!WaitMessage`):
```bash
grep -l "DAT_0066b5d0" re/decomp/functions/*.c
python3 -m tools.recomp gen re/pcode build/gen && grep -n "0x66b5d0" build/gen/*.c | head
```
Найти запись в `0x66b5d0` в сгенерированном WndProc (`f_0045a030`) и выяснить, на каком сообщении она происходит
(поиск по сравнениям `msg` рядом). Добавить отправку этого сообщения в `ShowWindow_`/`CreateWindowExA_` или в момент,
когда Windows его отправила бы. Записать вывод в `docs/bringup-log.md` и в спецификацию (раздел «Окно и цикл сообщений»).

- [ ] **Step 4: Ролики**

Если после `[COM] FilterGraph -> E_FAIL` игра падает или ждёт: найти вызывающую функцию (`0x40c390` → `0x40c530`),
создать `runtime/overrides.c`:
```c
#include "recomp.h"
/* 0x40c530: проигрывание AVI через DirectShow. Подмена: «ролик закончился», EAX = 0.
   Причина: DirectShow не эмулируется в вехе 1. */
static void ov_play_movie(CPU *c) {
    uint32_t ra = MEM32(c->ESP);
    c->ESP += 4;                       /* снять адрес возврата; cdecl — аргументы чистит вызывающий */
    c->EAX = 0;
    (void)ra;
}
void overrides_install(void) { override_add(0x0040c530u, ov_play_movie); }
```
Проверить по псевдокоду `0x40c530`, cdecl это или stdcall (`ret` или `ret N` в конце ассемблера: `grep -A3 "0x40c530" re/pcode/insns.jsonl | tail`),
и при stdcall снимать ещё `4*N`. Добавить `0x40c530` в `tools/recomp/overrides.txt`, вызывать генератор с
`--overrides tools/recomp/overrides.txt`, вызвать `overrides_install()` в `main.c` после `loader_load`.

- [ ] **Step 5: Приёмка**

Когда запуск без окна доходит до `[script] quit`:
1. Открыть `build/smoke/frame200.bmp`, `hover.bmp`, `after_click.bmp` и убедиться, что это главное меню, наведение
   меняет вид пункта, клик открывает подменю. Подобрать в `tests/smoke/menu.txt` кадры и координаты реального пункта меню.
2. Скопировать проверенные кадры в `re/reference/` (вне git — это изображения игры).
3. Ручная проверка с окном: `build/cmake/tanktics --game original/game --cd original/cd` — меню видно, мышь двигает курсор,
   наведение подсвечивает пункты, клик открывает подменю и возвращает обратно.

`tests/boot/test_menu.sh`:
```sh
#!/bin/sh
# Дымовой тест вехи 1: меню, наведение, клик. Эталоны — re/reference/*.bmp (снимаются вручную после приёмки).
set -eu
mkdir -p build/smoke
build/cmake/tanktics --game original/game --cd original/cd --headless --script tests/smoke/menu.txt > build/smoke/run.log 2>&1
for f in frame200 hover after_click; do
  test -f "build/smoke/$f.bmp" || { echo "FAIL: no $f.bmp"; tail -30 build/smoke/run.log; exit 1; }
  if [ -f "re/reference/$f.bmp" ]; then
    cmp -s "build/smoke/$f.bmp" "re/reference/$f.bmp" || { echo "FAIL: $f differs from reference"; exit 1; }
  fi
done
cmp -s build/smoke/frame200.bmp build/smoke/after_click.bmp && { echo "FAIL: click changed nothing"; exit 1; }
echo PASS
```

Run: `chmod +x tests/boot/test_menu.sh && tests/boot/test_menu.sh`
Expected: `PASS`.

- [ ] **Step 6: Полный прогон тестов и коммит вехи**

```bash
.venv/bin/pytest tests/py -q
(cd build/cmake && ctest --output-on-failure)
tests/boot/test_menu.sh
git add tests/boot/test_menu.sh docs/bringup-log.md runtime/overrides.c tools/recomp/overrides.txt src/main.c
git commit -m "Milestone 1: recompiled Tanktics reaches the main menu on macOS"
```
Expected: все тесты зелёные, `PASS`.
