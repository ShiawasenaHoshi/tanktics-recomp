# Режим высокого разрешения, часть A: инфраструктура и «большой буфер» — план реализации

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Игра работает с буфером мира 1472×1104 (вместо 736×552) при прежнем масштабе, и кадр попиксельно совпадает с обычным режимом. Это этапы 1–2 спеки `docs/superpowers/specs/2026-11-30-hires-design.md`.

**Architecture:**
- Новая возможность рекомпилятора — «переносимые адреса» (`--relocs`): заданные константы-адреса в сгенерированном C становятся глобальными переменными, которые хост может переназначить.
- Существующие `--overrides` + `override_add` позволяют подменять гостевые функции хостовыми, но только в нужном режиме. Без флага всё работает как раньше: dispatch находит оригинальную функцию.
- Каждая хостовая замена проверяется дифференциальным тестом: оригинальная функция и замена запускаются на одной гостевой памяти, результаты сравниваются с учётом другого шага строки.
- Итоговая проверка — два headless-прогона сценария с дампом кадра, сравнение байт в байт.

**Tech Stack:** C11, CMake/ctest, Python 3 (рекомпилятор, pytest), headless-сценарии `tests/smoke/*.txt`, декомпиляция `re/decomp/functions/0xADDR.c` (локальная, читать только для понимания поведения).

**Часть B** (масштаб ×2, ввод, способы увеличения земли, Android) пишется отдельным планом после этой части: её детали зависят от таблиц задачи 3.

## Global Constraints

- **Что не коммитим.** В git не попадают:
  - данные игры (`original/`, `disc/`);
  - сгенерированный код (`build/gen`);
  - декомпиляция (`re/`);
  - дампы кадров;
  - любые байты из `tankEngl.exe` или `tankdata.bin`.

  В нашем коде допустимы только адреса и смещения.
- **Без флага поведение не меняется.** Все существующие тесты проходят: ctest (сейчас 25), pytest, `tests/boot/test_menu.sh`, `tests/boot/test_audio.sh`.
- **Флаги:** `--hires-bigbuf` (буфер 1472×1104, масштаб 1 — тестовый режим этой части) и `--hires2x` (часть B; в этой части только разбирается и пока равен `--hires-bigbuf`).
- **Числа.** Обычный буфер — 736×552, 0x63300 байт, якорь плиток `0x67b0` = 36·736+48. Большой буфер — 1472×1104, 0x18cc00 байт, якорь при масштабе 1 = 36·1472+48 = 0xcf30. Окно на экран — 464×464, источник (216,44), приёмник (168,8) на экране с шагом 640.
- **Размер обзора и шаг строки — разные вещи.**
  - Поля вида `+0x1c`/`+0x1e` одновременно задают размер области обзора для 3D-проекции (`0x4059a0`) и шаг строки (`0x405b30` и другие).
  - В этой части (`--hires-bigbuf`) поля остаются **736×552** (логический размер), а шаг строки буфера берётся из `g_hires.buf_w` = 1472.
  - Поэтому каждый, кто использует `+0x1c` как шаг строки, заменяется хостовой функцией. Кто использует его как размер, остаётся как есть.
  - Классификацию даёт задача 3.
- **Соглашение для хостовых замен** (проверено ревью по `runtime/dispatch.c` и `build/gen`):
  - вызов cdecl, аргументы снимает вызывающий;
  - замена, которая вызывает оригинал `f_XXXXXXXX(c)`, делает это при том же ESP и сама ESP не трогает;
  - замена без вызова оригинала обязана в конце сделать `c->ESP += 4` (снять адрес возврата) и выставить `c->EAX`, если оригинал что-то возвращает;
  - дифф-тесты вызывают через `hd_call` (задача 4), который проверяет баланс ESP: `guest_call(..., cdecl=1)` его не проверяет.
- **Где живут замены.** Хостовые замены — в `src/hires/`, по одному файлу на группу. Регистрируются только в `hires_install()` и только при включённом флаге.
- **Кто пишет код.** Код пишет Composer (`composer-2.5[fast=false]`); ревью задач делает Grok (`grok-4.7-high`, read-only, таймаут 3600).
- **Сборка гостевого кода:** `python3 -m tools.recomp gen re/pcode build/gen --overrides src/hires/overrides.txt --relocs src/hires/relocs.txt`. Эту команду надо прописать в README вместо старой.

## Файлы

| Файл | Назначение |
|---|---|
| `tools/recomp/emit.py`, `tools/recomp/ops.py` | Поддержка `--relocs`: константа/адрес из списка → `g_reloc_XXXXXX`; генерация `build/gen/relocs.c` |
| `tools/recomp/__main__.py` | usage с `--relocs` |
| `tests/py/test_emit.py` | тесты relocs |
| `src/hires/hires.h`, `src/hires/hires.c` | режим, геометрия, `hires_install()`, разбор флагов |
| `src/hires/overrides.txt`, `src/hires/relocs.txt` | списки адресов для рекомпилятора (с комментариями) |
| `src/hires/buf.c` | выделение/очистка/проверки буфера, таблица строк |
| `src/hires/blit.c` | окно на экран, якорные заливки, прокрутка, миникарта, `0x41b470` |
| `src/hires/terrain.c`, `src/hires/terrain_shapes.h` | общий копировщик плиток по картам форм |
| `tools/hires/capture_shapes.c` (+ CMake-цель) | одноразовый снятие карт форм → `terrain_shapes.h` |
| `tests/c/test_hires_geom.c` | геометрия |
| `tests/c/test_hires_diff.c`, `tests/c/hires_diff.h` | дифференциальные тесты замен |
| `tests/boot/test_hires_bigbuf.sh`, `tools/hires/cmpframes.py` | попиксельное сравнение прогонов |
| `src/app.c` | флаги, вызов `hires_install` |
| `CMakeLists.txt` | новые исходники и тесты |
| `docs/upscale-recon.md` | таблицы разбора (задача 3) |
| `README.md` | команда генерации, флаги |

---

### Task 1: Переносимые адреса в рекомпиляторе (`--relocs`)

**Files:**
- Modify: `tools/recomp/ops.py` (методы `rd`, `wr`), `tools/recomp/emit.py` (`FunctionEmitter.__init__`, `generate`), `tools/recomp/__main__.py`
- Test: `tests/py/test_emit.py`

**Interfaces:**
- Produces:
  - файл relocs: строки `0xADDR  # комментарий`;
  - в сгенерированном C константа размера 4, равная ADDR, и адрес ram-varnode, равный ADDR, пишутся как `(uint32_t)g_reloc_ADDR` (ADDR — 8 hex-цифр в нижнем регистре, например `g_reloc_00509c58`);
  - `build/gen/relocs.c` определяет `uint32_t g_reloc_00509c58 = 0x509c58u;`;
  - `build/gen/funcs.h` объявляет `extern uint32_t g_reloc_00509c58;`.

- [ ] **Step 1: Write the failing tests** (дописать в `tests/py/test_emit.py`)

```python
def emit_r(insns, relocs):
    func = {"entry": 0x401000, "name": "t", "block": ".text", "ranges": [[0x401000, 0x401100]]}
    return FunctionEmitter(FakeModel((0x401000,)), RegFile(REGS), func, insns, set(), set(relocs)).emit()


def test_reloc_const_becomes_variable():
    ins = {"a": 0x401000, "n": 5, "m": "MOV", "f": 0x401000,
           "ops": [["COPY", ["register", 0, 4], [["const", 0x509c58, 4]]]]}
    src = emit_r([ins, RET], [0x509c58])
    assert "g_reloc_00509c58" in src
    assert "0x509c58u" not in src


def test_reloc_ram_address_becomes_variable():
    ins = {"a": 0x401000, "n": 5, "m": "MOV", "f": 0x401000,
           "ops": [["COPY", ["register", 0, 4], [["ram", 0x50a4f0, 4]]]]}
    src = emit_r([ins, RET], [0x50a4f0])
    assert "MEM32((uint32_t)g_reloc_0050a4f0)" in src


def test_non_reloc_const_unchanged():
    ins = {"a": 0x401000, "n": 5, "m": "MOV", "f": 0x401000,
           "ops": [["COPY", ["register", 0, 4], [["const", 0x509c5c, 4]]]]}
    assert "0x509c5cu" in emit_r([ins, RET], [0x509c58])


def test_generate_writes_relocs_c(tmp_path):
    from tools.recomp.emit import write_relocs
    write_relocs(str(tmp_path), {0x509c58, 0x50a4f0})
    text = (tmp_path / "relocs.c").read_text()
    assert "uint32_t g_reloc_00509c58 = 0x509c58u;" in text
    assert "uint32_t g_reloc_0050a4f0 = 0x50a4f0u;" in text
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `.venv/bin/pytest tests/py/test_emit.py -v`
Expected: FAIL (`FunctionEmitter` takes no relocs / `write_relocs` missing).

- [ ] **Step 3: Implement**
  - `FunctionEmitter.__init__(self, model, regfile, func, insns, overrides, relocs=frozenset())` сохраняет `self.relocs`.
  - В `ops.py` `OpTranslator` получает `ctx` (сам emitter) и использует `ctx.relocs`:

```python
# ops.py, в rd():
if space == "const":
    if size == 10:
        raise GenError("константа размера 10")
    if size == 4 and off in getattr(self.ctx, "relocs", ()):
        return "(uint32_t)g_reloc_%08x" % off
    return "(%s)0x%xu" % (self.ty(vn), off & ((1 << (size * 8)) - 1))
...
if space == "ram":
    return self.load_expr(size, self.ram_addr(off))

# wr(): тоже через self.ram_addr(off)
def ram_addr(self, off):
    if off in getattr(self.ctx, "relocs", ()):
        return "(uint32_t)g_reloc_%08x" % off
    return "(uint32_t)0x%xu" % off
```

  - В `emit.py`:

```python
def write_relocs(out_dir, relocs):
    lines = ['#include <stdint.h>']
    lines += ["uint32_t g_reloc_%08x = 0x%xu;" % (a, a) for a in sorted(relocs)]
    return write_if_changed(os.path.join(out_dir, "relocs.c"), "\n".join(lines) + "\n")

# в generate(): разбор "--relocs FILE" так же, как overrides;
# передать relocs в FunctionEmitter; вызвать write_relocs(out_dir, relocs) всегда (пустой файл тоже);
# в funcs.h добавить: "".join("extern uint32_t g_reloc_%08x;\n" % a for a in sorted(relocs))
```

  - `__main__.py` — usage: `gen PCODE OUT [--overrides FILE] [--relocs FILE]`.

- [ ] **Step 4: Run tests**

Run: `.venv/bin/pytest tests/py -q`
Expected: всё зелёное.

- [ ] **Step 5: Commit**

```bash
git add tools/recomp tests/py/test_emit.py
git commit -m "recomp: runtime-relocatable addresses (--relocs)"
```

---

### Task 2: Модуль режима, геометрия и регистрация замен

**Files:**
- Create: `src/hires/hires.h`, `src/hires/hires.c`, `src/hires/overrides.txt` (пока пустой, с шапкой-комментарием), `src/hires/relocs.txt` (пока пустой), `tests/c/test_hires_geom.c`
- Modify: `src/app.c` (флаги, вызов), `runtime/dispatch.c` (размер таблицы замен), `CMakeLists.txt` (добавить `src/hires/*.c` к цели `tanktics` и Android-цели; тест `hires_geom`), `README.md` (команда генерации)

**Interfaces:**
- Produces (`src/hires/hires.h`):

```c
#pragma once
#include <stdint.h>
#include "recomp.h"

typedef enum { HIRES_OFF = 0, HIRES_BIGBUF = 1, HIRES_X2 = 2 } HiresMode;

typedef struct {
    HiresMode mode;
    int scale;            /* 1 или 2: множитель мировых пикселей */
    int buf_w, buf_h;     /* 736×552 или 1472×1104 */
    uint32_t buf_bytes;   /* buf_w*buf_h */
    uint32_t anchor;      /* смещение якоря плиток: 36*scale*buf_w + 48*scale */
    int win_x, win_y;     /* источник окна в буфере: (216,44)*scale */
    int win_w, win_h;     /* 464*scale */
    int ext_w, ext_h;     /* логический размер обзора в полях +0x1c/+0x1e: 736×552 (OFF, BIGBUF) или 1472×1104 (X2) */
} HiresGeom;

void hires_geom(HiresMode mode, HiresGeom *g);
extern HiresGeom g_hires;              /* заполняется hires_set_mode */
void hires_set_mode(HiresMode mode);
int  hires_parse_arg(const char *arg); /* 1 — флаг распознан */
void hires_install(CPU *c);            /* регистрирует замены, если mode != OFF */
uint32_t hires_view(void);             /* MEM32(0x66ae88) — адрес структуры вида */
```

- [ ] **Step 1: Write the failing test** `tests/c/test_hires_geom.c`

```c
#include "test.h"
#include "hires/hires.h"

static void test_off(void) {
    HiresGeom g; hires_geom(HIRES_OFF, &g);
    CHECK_EQ(g.buf_w, 736); CHECK_EQ(g.buf_h, 552);
    CHECK_EQ(g.buf_bytes, 0x63300u); CHECK_EQ(g.anchor, 0x67b0u);
    CHECK_EQ(g.win_x, 216); CHECK_EQ(g.win_y, 44); CHECK_EQ(g.win_w, 464);
}
static void test_bigbuf(void) {
    HiresGeom g; hires_geom(HIRES_BIGBUF, &g);
    CHECK_EQ(g.scale, 1); CHECK_EQ(g.buf_w, 1472); CHECK_EQ(g.buf_h, 1104);
    CHECK_EQ(g.buf_bytes, 0x18cc00u); CHECK_EQ(g.anchor, 36u * 1472 + 48);
    CHECK_EQ(g.win_x, 216); CHECK_EQ(g.win_w, 464);
    CHECK_EQ(g.ext_w, 736); CHECK_EQ(g.ext_h, 552);
}
static void test_x2(void) {
    HiresGeom g; hires_geom(HIRES_X2, &g);
    CHECK_EQ(g.scale, 2); CHECK_EQ(g.anchor, 72u * 1472 + 96);
    CHECK_EQ(g.win_x, 432); CHECK_EQ(g.win_y, 88); CHECK_EQ(g.win_w, 928);
    CHECK_EQ(g.ext_w, 1472); CHECK_EQ(g.ext_h, 1104);
}
int main(void) { test_off(); test_bigbuf(); test_x2(); TEST_MAIN_END; }
```

(Макросы `CHECK`, `CHECK_EQ`, `TEST_MAIN_END` — из `tests/c/test.h`.)

- [ ] **Step 2: Run it to verify it fails**

Run: `cmake --build build/cmake -j8 && ctest --test-dir build/cmake -R hires_geom`
Expected: сборка падает (нет `hires.h`).

- [ ] **Step 3: Implement**
  - `hires_geom` по формулам из комментариев в структуре.
  - `hires_parse_arg`: `--hires-bigbuf` → `HIRES_BIGBUF`, `--hires2x` → `HIRES_X2`.
  - В `src/app.c` цикл флагов перед `else { unknown argument }` вызывает `hires_parse_arg(argv[i])`. После `loader_load` и до запуска гостя вызывается `hires_install(&cpu)`.
  - `hires_install` в этой задаче ничего не регистрирует. В следующих задачах сюда добавляются вызовы `hires_buf_install()` и другие.
  - `CMakeLists.txt`:
    - `src/hires/hires.c` и последующие файлы — в цели `tanktics` (SDL), Android и в тестовые бинарники, которым нужно;
    - `add_executable(test_hires_geom tests/c/test_hires_geom.c src/hires/hires.c)` с include `runtime win32 src tests/c` и линковкой как у `test_loader`, если нужен `rt`;
    - `add_test(NAME hires_geom ...)`.
  - `runtime/dispatch.c`: массив `overrides` увеличить до 256 и в `override_add` добавить проверку переполнения с `fatal`. Сейчас там 64 элемента без проверки.
  - В README заменить строки с `python3 -m tools.recomp gen re/pcode build/gen` на команду из Global Constraints.

- [ ] **Step 4: Run tests**

Run: `python3 -m tools.recomp gen re/pcode build/gen --overrides src/hires/overrides.txt --relocs src/hires/relocs.txt && cmake --build build/cmake -j8 && ctest --test-dir build/cmake && tests/boot/test_menu.sh`
Expected: всё зелёное, включая новый `hires_geom`.

- [ ] **Step 5: Commit**

```bash
git add src/hires src/app.c CMakeLists.txt tests/c/test_hires_geom.c README.md
git commit -m "hires: mode flags, geometry, install hook"
```

---

### Task 3: Разбор (этап 1 спеки) — таблицы для замен

Это исследовательская задача: её делает контроллер (Claude) с Grok, а не Composer. Результат — разделы в `docs/upscale-recon.md`. Без них задачи 5–9 не начинаются.

**Files:**
- Modify: `docs/upscale-recon.md`

- [ ] **Step 1: Поля структуры вида.** По `re/decomp/functions/0x447bf0.c` и вызову из `0x4488f0` составить таблицу: смещение поля, значение в режиме 640, формула, группа («мир» — удваивается в ×2, «экран» — нет, «буфер» — `+0x1c`/`+0x1e`/`+0x2e`). Отметить значения, зашитые внутри `0x447bf0` (0x30, 0x24, 0x2e0, 0x228).
- [ ] **Step 2: Список функций, читающих буфер мира или его геометрию.** Для каждого читателя `+0x1c`/`+0x1e` отметить роль: **шаг строки** (заменяется) или **размер обзора** (остаётся).
  - Пройтись по `grep -l "DAT_0066ae88 + 0x2e)\|DAT_0066ae88 + 0x1c)\|DAT_0066ae88 + 0x1e)\|0x67b0\|0x63300\|0x2e0\|0x2df\|0x2e1\|0x228"` в декомпиляции и по сгенерированному `build/gen`.
  - Для каждой функции записать:
    - что она делает;
    - что в ней зашито;
    - решение: «параметрична — оставить», «заменить в задаче N» или «reloc».
  - Обязательно включить из спеки, раздел «Что затрагивается», пункты А–Д:
    - `0x4be8c0`, `0x4bd160`, `0x4bd180`;
    - `0x405b30` и все читатели `0x509c58` (в `build/gen` их 38 мест плюс `0x50a4f0`);
    - якорь `0x67b0` в `0x4bd500`, `0x42a7b0`, `0x42a8c0`, `0x4bd290`, `0x41b610`, `0x417cf0`, `0x4175c0`;
    - `0x40dfd0`;
    - `0x43e8b0`, `0x42a760`, `0x42a820`, `0x42a8f0`, `0x42a980` и `DAT_00626398`;
    - `0x42ad20` и `0x4bf000`;
    - `0x41b470`;
    - `0x43a440`;
    - `0x41f9f0`, `0x4be500`, `0x42ab20`;
    - `0x42abf0` и вторая ветка того же вывода — `0x42ac50`: когда `DAT_0066aeb8 == 0`, источник (56,44), 624×464, приёмник (8,8);
    - `0x42ab80` и `0x42aca0`;
    - свёрнутые адреса, в которых уже нет константы 0x2e0: `0x7f58`, `0x7eb8`, `0x14a8`, `0x7eff` (искать в декомпиляции и `build/gen`);
    - `0x40df50` и второй вызывающий `0x4bd500` — `0x4ab5c0`;
    - наложения поверх обзора и пути «пиксель → мир» (этап 1 спеки).

  Примечание: `0x50a4f0`/`0x50a4f8` — это не таблица строк, а соседний массив записей по 8 байт (`0x404fe0`). Его не переносить.
- [ ] **Step 3: Статические таблицы.** `DAT_00626398`, `DAT_00692000`/`DAT_00692018`/`DAT_00692030`: размер, кто заполняет (статические данные exe или код), формула значений. Если значения — это `строка·736`, то в режиме большого буфера таблицу нужно пересчитать (relocate или заменить читателя).
- [ ] **Step 4: 17 веток по биту режима** и `0x4059a0` (по ассемблеру: `re/pcode/insns.jsonl` или REA `procedure_assembly`). Для каждой константы определить её роль. Это нужно для части B, но записывается сейчас.
- [ ] **Step 5: Ревью Grok** таблиц (read-only, timeout 3600): что пропущено. Исправить.
- [ ] **Step 6: Commit**

```bash
git add docs/upscale-recon.md
git commit -m "docs: hires stage-1 tables"
```

---

### Task 4: Дифференциальный стенд и попиксельное сравнение прогонов

**Files:**
- Create: `tests/c/hires_diff.h`, `tests/c/test_hires_diff.c`, `tools/hires/cmpframes.py`, `tests/boot/test_hires_bigbuf.sh`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces (`tests/c/hires_diff.h`):

```c
#pragma once
#include <stdint.h>
#include "recomp.h"
/* Загружает tankEngl.exe (путь из argv[1]) в гостевую память и готовит CPU. Возвращает 0 при успехе. */
int  hd_init(CPU *c, const char *exe);
/* Создаёт фиктивную структуру вида в куче гостя: копию 0x80 байт, буфер мира w×h, заполненный шаблоном seed; пишет её адрес в 0x66ae88. */
uint32_t hd_make_view(int buf_w, int buf_h, uint32_t seed);
/* Вызов оригинальной гостевой функции (cdecl) напрямую через f_XXXXXXXX, минуя overrides. Проверяет баланс ESP (CHECK). */
uint32_t hd_call_orig(CPU *c, GuestFnPtr f, int argc, const uint32_t *args);
/* Вызов по адресу через dispatch (то есть замена, если зарегистрирована). Проверяет баланс ESP (CHECK). */
uint32_t hd_call(CPU *c, uint32_t addr, int argc, const uint32_t *args);
/* Сравнивает окно (x,y,w,h) буфера A (шаг pa) и буфера B (шаг pb), оба в гостевой памяти. Возвращает число отличающихся байт. */
uint32_t hd_cmp_rect(uint32_t a, int pa, uint32_t b, int pb, int x, int y, int w, int h);
```

  - `tools/hires/cmpframes.py A.bmp B.bmp [--scale 2] [--rect x,y,w,h]`. Выход 0, если равны (при `--scale 2` A увеличивается ближайшим соседом перед сравнением). Печатает число и рамку различий и сохраняет `diff.png` рядом с B.
  - `tests/boot/test_hires_bigbuf.sh`:
    - гоняет `tests/smoke/tutorial.txt` дважды — без флага и с `--hires-bigbuf`;
    - дампит кадры, которые есть в сценарии: 800, 1100, 1250, 1550, 2300. Пути в сценарии зашиты (`build/smoke/tut_XXXX.bmp`), поэтому скрипт делает две копии сценария через `sed` с путями `build/hires_cmp/{off,big}/` и запускает каждую;
    - сравнивает пары через `cmpframes.py`.

- [ ] **Step 1: Write the test that the harness itself works**

```c
/* tests/c/test_hires_diff.c */
#include "test.h"
#include "hires_diff.h"
#include "funcs.h"
static CPU cpu;
static void test_clear_is_same_on_same_geometry(void) {
    uint32_t v = hd_make_view(736, 552, 1);
    uint32_t buf = MEM32(v + 0x2e);
    hd_call_orig(&cpu, f_004bd160, 0, NULL);          /* очистка 0x63300 байт */
    CHECK_EQ(MEM8(buf), 0); CHECK_EQ(MEM8(buf + 0x632ff), 0);
}
int main(int argc, char **argv) {
    CHECK(argc > 1 && hd_init(&cpu, argv[1]) == 0);
    test_clear_is_same_on_same_geometry();
    TEST_MAIN_END;
}
```

  CMake: `add_executable(test_hires_diff tests/c/test_hires_diff.c tests/c/hires_diff.c src/hires/*.c)`, линковка как у `test_loader` (`rt gen rt plat_null`), `add_test(NAME hires_diff COMMAND test_hires_diff ${CMAKE_SOURCE_DIR}/original/game/tankEngl.exe)`.

- [ ] **Step 2: Run** `ctest --test-dir build/cmake -R hires_diff` — FAIL (no harness).
- [ ] **Step 3: Implement** `tests/c/hires_diff.c`:
  - `hd_init` — по образцу `tests/c/test_loader.c`: `loader_load` и стек гостя, плюс регистрация модулей win32 так же, как это делает `src/app.c`, — `kernel32_register()` и остальные. Без этого `0x4182b0` (заливка памяти) упадёт на импорте `IsBadWritePtr`.
  - `hd_make_view` — `heap_alloc(0x80,1)`; buf = `heap_alloc(w*h,0)`, заполнить `(i*seed*2654435761u)>>24`; `WMEM16(v+0x1c,w); WMEM16(v+0x1e,h); WMEM32(v+0x2e,buf); WMEM8(v+0x3b, 2)`; `WMEM32(0x66ae88, v)`.
  - `hd_call_orig` и `hd_call` — как `guest_call`: пушат аргументы и адрес возврата `GUEST_RETURN`, потом вызывают `f(c)` или `dispatch(c, addr)`. После возврата `CHECK_EQ(c->ESP, esp0 - 4*argc)` (вызывающий ещё не снял аргументы), затем `c->ESP = esp0`.
  - `cmpframes.py` — Pillow + numpy (системный python3; в шапке скрипта сказано, что нужны `pillow` и `numpy`).
- [ ] **Step 4: Run** `ctest --test-dir build/cmake -R hires_diff` → PASS. Затем `tests/boot/test_hires_bigbuf.sh`: пока флаг ничего не делает, кадры совпадают — PASS.
- [ ] **Step 5: Commit**

```bash
git add tests/c/hires_diff.h tests/c/hires_diff.c tests/c/test_hires_diff.c tools/hires/cmpframes.py tests/boot/test_hires_bigbuf.sh CMakeLists.txt
git commit -m "hires: differential harness and frame comparison"
```

---

### Task 5: Буфер 1472×1104 — выделение, очистка, проверки, таблица строк 3D

**Files:**
- Create: `src/hires/buf.c`
- Modify: `src/hires/hires.c` (`hires_install` → `hires_buf_install`), `src/hires/overrides.txt`, `src/hires/relocs.txt`, `tests/c/test_hires_diff.c`

**Interfaces:**
- Consumes: `g_hires`, `hires_view()`, `override_add(addr, fn)`, `g_reloc_00509c58`, `hd_call`, `hd_call_orig`.
- Produces: `void hires_buf_install(void);` (внутри `override_add` для `0x4be8c0`, `0x4bd160`, `0x4bd180`, `0x42a7b0`, `0x405b30`; перенос таблицы строк). `0x447bf0` в этой части не заменяется: поля размера остаются 736×552.

**Поведение замен** (каждая повторяет оригинал из `re/decomp/functions/<адрес>.c`; меняется только перечисленное):
- **`0x405b30(base)`.** Таблица строк заполняется **снизу вверх**: `table[h-1] = base`, …, `table[0] = base + (h-1)*шаг`. Здесь h = `+0x1e` (логическая высота), шаг = `g_hires.buf_w` вместо `+0x1c`.
- **`0x4be8c0`** — то же, что оригинал, но размер `g_hires.buf_bytes` вместо 0x63300.
- **`0x4bd160`** очищает `g_hires.buf_bytes`.
- **`0x4bd180(x, y, w, h, color)`:**
  - аргументы — ширина и высота, а не второй угол;
  - шаг `g_hires.buf_w` вместо 0x2e0;
  - граница `g_hires.buf_bytes`;
  - пределы 0x27f/0x1df оставить: это координаты от якоря при масштабе 1;
  - вызывает `0x42a7b0` через dispatch.
- **`0x42a7b0(addr, w, h, color)`** — заливка: `addr + g_hires.anchor`, шаг `g_hires.buf_w`. Оригинал прибавляет 0x67b0 и шагает на 0x2e0−w.
- **Таблица строк.** При установке выделить `heap_alloc(1104*4, 1)` (запас под часть B) и присвоить `g_reloc_00509c58` её адрес.
  - В `relocs.txt` — только `0x509c58`, с комментарием.
  - Ревью подтвердило: все 38 мест в `build/gen` имеют вид `0x509c58u + индекс*4`.
  - `0x50a4f0` не трогать.

- [ ] **Step 1: Write failing diff tests** (в `test_hires_diff.c`)

```c
static void test_rowtable_fill_bigbuf(void) {
    hires_set_mode(HIRES_BIGBUF); hires_buf_install();
    uint32_t v = hd_make_view(1472, 1104, 2);
    uint32_t buf = MEM32(v + 0x2e);
    uint32_t a[1] = { buf };
    WMEM16(v + 0x1c, 736); WMEM16(v + 0x1e, 552);                 /* логический размер */
    uint32_t after = MEM32(0x50a4f8);
    hd_call(&cpu, 0x405b30, 1, a);                               /* замена */
    CHECK_EQ(MEM32(g_reloc_00509c58 + 551 * 4), buf);            /* снизу вверх */
    CHECK_EQ(MEM32(g_reloc_00509c58 + 0), buf + 551u * 1472);
    CHECK_EQ(MEM32(0x50a4f8), after);                            /* соседний массив не тронут */
}
```


```c
static void test_bounds_fill_bigbuf(void) {
    /* 0x4bd180(x0,y0,x1,y1,color): замена в BIGBUF пишет прямоугольник по шагу 1472 */
    hires_set_mode(HIRES_BIGBUF); hires_buf_install();
    uint32_t v = hd_make_view(1472, 1104, 3);
    uint32_t buf = MEM32(v + 0x2e);
    uint32_t args[5] = { 10, 20, 7, 3, 0x55 };                  /* x, y, w, h, color */
    hd_call(&cpu, 0x4bd180, 5, args);                            /* замена → замена 0x42a7b0 */
    CHECK_EQ(MEM8(buf + g_hires.anchor + 20 * 1472 + 10), 0x55);
    CHECK_EQ(MEM8(buf + g_hires.anchor + 22 * 1472 + 16), 0x55);
    CHECK(MEM8(buf + g_hires.anchor + 22 * 1472 + 17) != 0x55);  /* w=7: x 10..16 */
    CHECK(MEM8(buf + g_hires.anchor + 23 * 1472 + 10) != 0x55);  /* h=3: y 20..22 */
}
```

(Дополнительно — дифф-тест по шаблону задачи 6: оригинал на виде 736 против замены на виде 1472, сравнить весь мировой прямоугольник.)

- [ ] **Step 2: Run** `ctest -R hires_diff` — FAIL.
- [ ] **Step 3: Implement** `src/hires/buf.c`; добавить адреса в `overrides.txt`, перегенерировать `build/gen`, собрать.
- [ ] **Step 4: Run** `ctest --test-dir build/cmake && tests/boot/test_menu.sh` → PASS. `test_hires_bigbuf.sh` на этой задаче может падать: остальные места ещё не заменены. Записать в отчёт, какие кадры отличаются.
- [ ] **Step 5: Commit**

```bash
git add src/hires tests/c/test_hires_diff.c
git commit -m "hires: 1472x1104 world buffer allocation, bounds, 3D row table"
```

---

### Task 6: Якорные заливки, окно на экран, миникарта, `0x41b470`, первый вывод

**Files:**
- Create: `src/hires/blit.c`
- Modify: `src/hires/hires.c`, `src/hires/overrides.txt`, `tests/c/test_hires_diff.c`

**Interfaces:**
- Produces: `void hires_blit_install(void);`

**Источник истины по списку и формулам — `docs/upscale-recon.md`, раздел «Stage 1 tables», таблицы B и C.** Если таблица и этот список расходятся, верна таблица.

Дополнительно к списку ниже, по решению из таблицы B: помощники с аргументом шага получают замены, которые подставляют `g_hires.buf_w`, когда указатель поверхности лежит внутри буфера мира (`[buf, buf+buf_bytes)`), а переданный шаг равен логической ширине `+0x1c`. Это `0x4bd310`, `0x4be570`, `0x4be490`, `0x4be500`, `0x4be5e0`, `0x4be650`, `0x4be9a0`, а также низкоуровневые `0x42aa10`, `0x42aaa0`, `0x42ab20`, `0x42ab80`. Достаточно заменить нижний уровень, если все пути идут через него: проверить по декомпиляции и выбрать минимальный набор. Ещё `0x42a8c0`: якорь и дыра строки `(P−640)/4`.

**Замены** (у каждой те же аргументы и тот же результат, что у оригинала, но с шагом `g_hires.buf_w` и якорем `g_hires.anchor`):
- `0x42a8c0`, `0x4bd290`, `0x41b610`, `0x417cf0`, `0x4175c0`: в каждой есть `+0x67b0`. Если функция кроме якоря параметрична, замена — копия оригинала с якорем из `g_hires`.
- `0x42abf0(world, screen)` — окно 464×464 из `(win_x,win_y)` буфера с шагом `buf_w` в экран со смещением `8*640+168` и шагом 640. Аргументы такие, как их кладёт `f_004be860`.
- `0x42ac50` — вторая ветка вывода: источник (56,44), 624×464, приёмник (8,8), шаг источника `buf_w`.
- `0x42ab80` и `0x42aca0` — по решению задачи 3.
- Свёрнутые адреса `0x7f58`, `0x7eb8`, `0x14a8`, `0x7eff`: везде, где задача 3 нашла их в функциях, работающих с буфером мира, пересчитать как (строка, столбец) в шаге 736 → то же в шаге `buf_w`.
- `0x42ad20` — миникарта:
  - источник `+0x7eff` пересчитать как (строка, столбец) от начала буфера в шаге 736 → то же (строка, столбец) в шаге `buf_w`;
  - шаги `0x2df`/`0x2e1` → `buf_w-1`/`buf_w+1`.
- `0x41b470` — копирование прямоугольника из буфера мира с шагом `buf_w`.
- `0x4be500` / `0x42ab20` (путь `0x41f9f0`) — по выводу задачи 3. Если источник — буфер мира, то же правило шага.

- [ ] **Step 1: Write failing diff tests.** На каждую замену один тест по шаблону:
  1. сделать вид 736×552 с seed s;
  2. вызвать оригинал `f_XXXXXXXX` → снимок результата A;
  3. сделать вид 1472×1104, в котором область мира скопирована из первого: каждая строка y буфера 736 → строка y буфера 1472, столбцы 0..735;
  4. вызвать через `guest_call` (замена) → снимок B;
  5. `hd_cmp_rect(A, шагA, B, шагB, …) == 0`.

  Для функций, пишущих на экран (`0x42abf0`, `0x42ad20`), снимок — это экранный буфер 640×480 (выделить `heap_alloc(640*480)` и передать, как это делает игра).

```c
static void copy_world(uint32_t src, int ps, uint32_t dst, int pd) {
    for (int y = 0; y < 552; y++) for (int x = 0; x < 736; x++)
        WMEM8(dst + y * pd + x, MEM8(src + y * ps + x));
}
static void test_window_copy(void) {
    uint32_t scrA = heap_alloc(640 * 480, 1), scrB = heap_alloc(640 * 480, 1);
    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 7);
    uint32_t a[2] = { MEM32(v1 + 0x2e), scrA };
    hd_call_orig(&cpu, f_0042abf0, 2, a);
    hires_set_mode(HIRES_BIGBUF); hires_blit_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    copy_world(MEM32(v1 + 0x2e), 736, MEM32(v2 + 0x2e), 1472);
    uint32_t b[2] = { MEM32(v2 + 0x2e), scrB };
    hd_call(&cpu, 0x42abf0, 2, b);
    CHECK_EQ(hd_cmp_rect(scrA, 640, scrB, 640, 0, 0, 640, 480), 0u);
}
```

  (В тестах вызывать через `hd_call`, а не `guest_call`.)
- [ ] **Step 2: Run** — FAIL.
- [ ] **Step 3: Implement** `src/hires/blit.c`, регистрация в `hires_install`, адреса в `overrides.txt`, перегенерация.
- [ ] **Step 4: Run** `ctest` (все) и `tests/boot/test_menu.sh` → PASS.
- [ ] **Step 5: Commit**

```bash
git add src/hires tests/c/test_hires_diff.c
git commit -m "hires: anchor fills, window copy, minimap on resizable world buffer"
```

---

### Task 7: Прокрутка

**Files:**
- Modify: `src/hires/blit.c` (или новый `src/hires/scroll.c`, если файл перевалит за ~400 строк), `src/hires/overrides.txt`, `tests/c/test_hires_diff.c`

**Interfaces:**
- Produces: `void hires_scroll_install(void);`

**Замены:**
- `0x42a760`, `0x42a820`, `0x42a8f0`, `0x42a980` — копирование и сдвиг полос буфера при прокрутке.
- Таблица `DAT_00626398`: по выводу задачи 3 заменить чтение таблицы вычислением, если её значения — `строка·736` или подобные.
- Сама `0x43e8b0` параметрична по `+0x1c`. Если задача 3 найдёт в ней зашитые величины, её тоже заменить.

- [ ] **Step 1: Write failing diff tests.** Тот же шаблон, что в задаче 6. Сравнивается весь мировой прямоугольник 736×552 после вызова.
- [ ] **Step 2: Run** — FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest` → PASS.
- [ ] **Step 5: Commit**

```bash
git add src/hires tests/c/test_hires_diff.c
git commit -m "hires: scrolling on resizable world buffer"
```

---

### Task 8: Земля — карты форм и общий копировщик вместо `0x4bd500`

**Files:**
- Create: `tools/hires/capture_shapes.c`, `src/hires/terrain_shapes.h` (генерируемый, коммитится — это только смещения), `src/hires/terrain.c`
- Modify: `CMakeLists.txt` (цель `capture_shapes`, не в `all`), `src/hires/overrides.txt`, `src/hires/hires.c`, `tests/c/test_hires_diff.c`

**Interfaces:**
- Produces:
  - `terrain_shapes.h`:
    ```c
    typedef struct { uint8_t part; uint16_t src; int16_t dx, dy; } ShapePix;
    /* part — какой из (до 4) результатов 0x4bd3b0 был источником (порядок вызовов в 0x4bd500);
       src — байт внутри варианта 0x1440 (уже с учётом констант вроде +0xd8, +0x5e8); dx,dy — от якоря тайла */
    static const ShapePix SHAPE_PIX[]; static const uint32_t SHAPE_START[65];
    ```
    Для каждого кода формы 0..63 — список «пиксель плитки 72×72 (индекс 0..5183) → смещение (dx,dy) от якоря тайла». Здесь «якорь тайла» — точка, которую `0x4bd500` получает из координат тайла: `iVar7 + buffer + 0x67b0 + DAT_00692000[iVar6]` в шаге 736, разложенная в (x,y).
  - `void hires_terrain_install(void);` — замена `0x4bd500(short *tile, view)`.

**Как снимаются карты (`capture_shapes`):**
1. `hd_init` и вид 736×552.
2. Для кода формы k: сделать фиктивные записи тайла `param_1` так, чтобы `0x4bd500` пошла в `case k`.
   - Поля тайла (`+0`, `+2`, `+6`, `+0xa..+0xf`) разобрать по `0x4bd500.c` / `0x4bd3b0.c`.
   - `0x4bd500` выходит сразу, если любой `0x4bd3b0` вернул 0. Это случается при бите 0x20, при `byte>>2` вне 0..4 и при ниббле вне case. Значения подобрать так, чтобы все части вернули указатели.
   - Индекс таблицы строк `tile_y - short(view+6) + 0x24` должен попадать в таблицу `DAT_00692000`.
   - Варианты плиток подставить через указатели `view+0x44..+0x74` на пробные плитки.
3. Для каждой части (0..3) отдельная серия прогонов: пробный узор только в варианте этой части, остальные три части указывают на плитку с постоянным маркером. Проход 1 — пробная плитка `p[i] = i & 0xff`, проход 2 — `p[i] = i >> 8`. Буфер перед каждым проходом залить маркером `0xEE`, плюс третий прогон с маркером `0x11`, чтобы отличить запись значения `0xEE` от прозрачности.
4. Пиксели, записанные в обоих прогонах маркеров, дают пары (индекс источника, позиция в буфере). Позицию перевести в (dx,dy) относительно якоря тайла.
5. Вывести `terrain_shapes.h`.

   Если `case k` не существует или пуст, у формы пустой список.
6. Якорь тайла. `DAT_00692000`/`DAT_00692018`/`DAT_00692030` — один массив со сдвигом на 6 и 12 dword. Его значения — байтовые смещения при шаге 736. Хост раскладывает их в (x, y) и собирает заново как `y*buf_w + x`; сырые dword не использовать.

**Замена `0x4bd500`:**
- Повторяет вход оригинала: координаты, проверки `0x4bd3b0`, бит режима. Затем для каждой из (до 3) плиток формы копирует по `SHAPE_PIX`.
- Источник — указатель варианта, который вернул бы `0x4bd3b0`.
- Назначение — `buf + якорь_тайла(scale) + dy*scale*buf_w + dx*scale`. При scale=2 каждый пиксель источника становится 2×2 из плитки 144×144 (это часть B; здесь scale всегда 1).

- [ ] **Step 1: Write failing diff test**

```c
static void test_terrain_all_shapes(void) {
    for (int k = 0; k < 64; k++) {
        /* A: оригинал f_004bd500 на виде 736×552; B: замена на виде 1472×1104 (BIGBUF) */
        /* тот же тайл и те же пробные плитки; сравнить мировой прямоугольник 736×552 */
        CHECK_EQ(hd_terrain_case_diff(&cpu, k), 0u);
    }
}
```

  (`hd_terrain_case_diff` — помощник в `hires_diff.c`, использует ту же подготовку тайла, что `capture_shapes`. Общий код подготовки тайла — в `tests/c/hires_diff.c`, `capture_shapes.c` его включает.)
- [ ] **Step 2: Run** — FAIL.
- [ ] **Step 3: Implement**:
  - `capture_shapes`;
  - сгенерировать `terrain_shapes.h` (`build/cmake/capture_shapes original/game/tankEngl.exe > src/hires/terrain_shapes.h`);
  - замена.
- [ ] **Step 4: Run** `ctest` → PASS.
- [ ] **Step 5: Commit**

```bash
git add tools/hires/capture_shapes.c src/hires/terrain_shapes.h src/hires/terrain.c src/hires CMakeLists.txt tests/c
git commit -m "hires: terrain tile copier from captured shape maps"
```

---

### Task 9: Остальные пользователи буфера и итог: кадры совпадают

**Files:**
- Modify: `src/hires/*.c`, `src/hires/overrides.txt`, `tests/c/test_hires_diff.c`, `README.md`, `docs/upscale-recon.md`

- [ ] **Step 1: Закрыть оставшиеся пункты таблицы задачи 3** (`docs/upscale-recon.md`, «Stage 1 tables»). Сюда входят прямые пользователи шага: `0x43a440` и писатели теней/спрайтов `0x46c380`, `0x46bf60`, `0x46bb10`, `0x46b920`, `0x46b750`.
  - `0x40dfd0` (зашитые 0x30/0x24 против размеров буфера: в BIGBUF сравнивать с прежними 736/552, а не с полями);
  - `0x43a440` (спрайты: отсечение x<200, y<0xbc);
  - `0x448710` и `0x46a120` (центр = размер − 0x60/0x48: в BIGBUF вычитать так, чтобы центр не сдвинулся);
  - всё прочее, что таблица пометила «заменить».

  На каждую замену — дифф-тест по шаблону задачи 6.
- [ ] **Step 2: Run** `tests/boot/test_hires_bigbuf.sh`. Expected: все 4 пары кадров совпадают байт в байт. Если нет — `cmpframes.py` покажет рамку отличий. Найти, кто пишет в эту область (`superpowers:systematic-debugging`), добавить замену, повторить.
- [ ] **Step 3: Проверка поведения.** `python3 tools/jev/agent.py --mission training1 …` с флагом `--hires-bigbuf` (агент собирает командную строку сам, `tools/jev/agent.py` строки ~558–560: добавить параметр `--game-arg`, который можно повторять, и тест в `tests/py/test_jev_agent.py`). Ожидание: этап проходит, как без флага.
- [ ] **Step 4: Проверка, что без флага ничего не изменилось:** `ctest`, `.venv/bin/pytest tests/py -q`, `tests/boot/test_menu.sh`, `tests/boot/test_audio.sh`.
- [ ] **Step 5: Документация.** README: флаг `--hires-bigbuf` как тестовый режим; в `docs/upscale-recon.md` — итог этапа 2.
- [ ] **Step 6: Commit**

```bash
git add src/hires tests README.md docs/upscale-recon.md
git commit -m "hires: 1472x1104 world buffer renders identical frames"
```

---

## После части A

Пишется план части B по спеке (этапы 3–6):
- удвоение мировых величин и проекции по таблицам задачи 3;
- плитки 144×144 и способы `nearest`/`bicubic`/`scale2x`/`cache` со скриптом `tools/upscale/tiles.py`;
- спрайты ×2;
- вывод 1280×960 в `dx/ddraw.c` и платформах;
- ввод и проверка Jev;
- Android и замер кадров в секунду.

Главный тест части B: при заглушенном 3D кадр ×2 в режиме `nearest` равен кадру обычного режима, увеличенному ×2.
