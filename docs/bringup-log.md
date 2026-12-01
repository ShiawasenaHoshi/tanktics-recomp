# Bring-up log — Tanktics recompiler milestone 1

Записи об отклонениях при запуске переведённого бинарника на macOS. Без изменений кода игры.

| Task | Симптом | Причина | Исправление | Тест |
|------|---------|---------|-------------|------|
| 2 | `dispatch: no function at 0x…` для адресов внутри уже сгенерированных тел | ExportPcode находил внутренние call-цели как новые entry | Фильтрация «code-pointer candidates inside existing bodies» в `tools/export.sh` / генераторе | pytest `tests/py`, повторный `gen` |
| 4 | Расхождение Unicorn diff на 8/16-битных BIN | Промоушен знака в C при эмиссии бинарных операций | Исправление в `ops.py` / эмиттере | `test_ops.py`, ctest `runtime_core` |
| 7 | Остановка на FWAIT+x87 в diff | Слитый FWAIT с выдачей `count=1` | Доработка прогона x87 в `test_diff.py` | ctest `runtime_core` |
| 9 | Зависание до цикла сообщений; нехватка импортов | Ранние `files.c`/`paths.c`, `LoadLibrary`/`GetProcAddress` | Реализация kernel32/user32 минимума, boot до `wvsprintfA` | `tests/boot/test_boot.sh`, ctest `loader`/`msgq` |
| 11 | Assert `ldandsv.c` / zero-size alloc | `DLANG=1` → пустая текстовая группа; без `Tank.ini`/`HSTABLE` | `prepare_game.sh` извлекает installer cabinet | `tests/c/test_paths.c`, ручной boot |
| 11 | Зависание в message loop / нет таймеров | Таймеры Win32 не срабатывали от `GetTickCount` | `timer_add` от host ticks, `MsgWaitForMultipleObjects` | ctest `msgq` |
| 11 | `E_NOINTERFACE` на `IDirectInputDevice2A` | Только vtable `IDirectInputDeviceA` | `Dev_QI` → `IDirectInputDevice2A`, Poll/FF stubs | `tests/c/test_dinput.c` |
| 11 | Boot без верхней границы времени | Интерактивный прогон зависал в CI | `tests/boot/run_bounded.sh` | используется во всех boot-тестах |
| 12 | Отсутствие `Tank.ini`, `HSTABLE` | Игра не из дистрибутива в git | `scripts/prepare_game.sh` | paths test |
| 13 | Неверная палитра главного меню | 8-битный primary без корректной DDS/palette path | DirectDraw present + palette в flip path | smoke `frame200.bmp`, palette fix commits |
| 14 | Клик по меню не реагирует; наведение частично работало | `USER32!GetKeyState` всегда 0; `Mousec.cpp` путь `FUN_00459420` читает VK_LBUTTON/RBUTTON из GetKeyState | Реальный GetKeyState от `plat_mouse` / `plat_keys` | ctest `user32`, расширен `test_dinput` (DIMOUSESTATE кнопки) |
| 14 | Подменю после клика не открывается | После GetKeyState подсветка кнопки есть, но `FUN_0042d490` не переводит `DAT_0066ae94` — вероятно нужно совпадение «крана» с панелью или WM→`DAT_00668530` при `DAT_0066ae31!=0` | Частично: скрипт с пошаговым `move`; подменю визуально не достигнуто в headless smoke | `tests/boot/test_menu.sh` (кадры различаются, quit достигнут) |
| 14 fix | Кадр замирает после клика; Miles «играет» вечно | `_AIL_*_status` возвращали 0 вместо «готово» (sample **4**, stream/redbook **2** по `0x43e280` / `0x43e820`) | `audio/mss32.c`: SampleStatus=4, Stream/Redbook=2 | `tests/c/test_mss32.c` |
| 14 fix | Следы магнита-курсора (несколько спрайтов) | `Flip` менял местами указатели пикселей — save-under курсора восстанавливался в другой буфер | `Flip`: копирование back→front без swap | `tests/c/test_ddraw.c` (flip) |
| 14 fix | — | Диагностика шумных импортов | `--trace-skip`, `--trace-from-frame` | `tests/c/test_trace.c`, `tests/boot/test_trace.sh` |
| 14 fix2 | Клик/drag не доходят до игры | `GetDeviceData` всегда 0; кнопки только из буфера DirectInput | Кольцо событий в `platform/input.c`, push из SDL/script; `Dev_GetDeviceData` + `SetProperty(DIPROP_BUFFERSIZE)` | `tests/c/test_dinput.c` |
| 14 fix3 | Клик не регистрируется в `FUN_00459420` | `GetKeyState` возвращал `0x8000`, младший байт 0; игра хранит `(char)SVar1` | Возврат `0xFFFFFF80` при нажатой кнопке | `tests/c/test_user32.c` (`(int8_t)` младший байт 0x80) |
## Final review fixes (pre-merge milestone 1)

| Area | Change |
|------|--------|
| Guest arithmetic | `op_shld`/`op_srem64`: overflow `INT64_MIN/-1` → `fatal_div0`; heap `klass` cap |
| DirectDraw | `Blt`/`BltFast`: clip rects, chunked copy; `Release` frees pixels + COM slot; 16-bit present via guest LE bytes |
| Resources | `hostobj_free` freelist; `vm_release` + reuse; COM object slot recycle |
| Win32 | `IsBadReadPtr`, `WriteFile` bad handle, `FindFirstFile` zeroed `WIN32_FIND_DATA`, `GetUserDefaultLCID=0x0409`, `GetCurrentDirectoryA` keeps trailing `\` |
| Portability | Portable `sha256` (no CommonCrypto); `MEM*` byte path on big-endian hosts |
| Boot CI | `run_bounded.sh`: foreground run + wall timeout (SDL/macOS breaks on `&`) |

| final review | `test_menu.sh` SIGTRAP in DD_Release after enumerate probe | Shared host refcount on IDirectDraw vs IDirectDraw2 | Per-interface COM refs in `com.c`; host freed when last iface Release hits 0 | `tests/c/test_com_refs.c`, `test_menu.sh` |

## Android milestone 2 (emulator bring-up)

| Task | Symptom | Cause | Fix | Test |
|------|---------|---------|-------------|------|
| 3 | `tankEngl.exe: Permission denied` on `externalDataPath` | `adb push` into scoped `Android/data/…` leaves shell-owned files; app uid cannot `fopen` | Stage via `/data/local/tmp`, copy with `adb shell run-as` into app internal `files/`; `android:debuggable="true"` on debug APK | `tools/android/smoke.sh` |
| 3 | Still EACCES after run-as copy | `android_main` used `externalDataPath` while data lived under `internalDataPath` (`/data/user/0/…/files`) | Pass `internalDataPath` + `/game`, `/cd` to `tanktics_run` | `smoke.sh` menu screenshot |
| 3 | `…/files/files/game: No such file or directory` | `internalDataPath` already ends in `/files` | Drop extra `/files` segment in argv paths | `smoke.sh` |
| 3 | Blue frame reads orange/brown; R/B swapped | `plat_present8` stored `0xAARRGGBB` as uint32 → BGRX in `WINDOW_FORMAT_RGBX_8888` | `android_fb_pack_rgbx` writes R,G,B,X bytes; shared `tests/c/test_android_fb.c` | `ctest android_fb` |
| 3 | 4:3 menu stretched on 2992×1344 | Full-window blit ignored aspect | Letterbox buffer via `android_fb_geometry` + horizontal offsets; touch remap in `android_fb_touch_to_game` | `ctest android_fb`, `smoke.sh` |

## Gameplay (gameplay-m3)

- **Unresolved jump tables.** Starting Training Level 1 died at `dispatch: no function at 0x46e8c9` in C3DINIT:
  `jmp [0x46ea84 + ebp*4]` at 0x46e8c2 had one flow and undisassembled cases. ExportPcode now reads such tables,
  disassembles the targets, adds computed-jump references and fixes up the function body (350 of 363 indirect jumps
  now have >1 target). Test: `tests/py/test_export.py`.
- **Level runs.** Training Level 1 loads: intro flyover with tutorial texts, then "GO!" and the timer starts.
- **Controls (from the game's texts).** Mouse moves the crane; right click toggles the magnet; left click selects /
  orders tanks; CTRL+left = force attack; C cruise, V thrust, TAB panel mode, F3.
- **Crane model.** The crane stays near the top centre of the screen and the world scrolls under it; mouse *movement*
  (not position) moves the crane ("absolute mode" in the readme means 1:1 deltas). Its ground shadow shows what is
  under the magnet. Clicks during the intro flyover are ignored. Grabbing an object via scripted moves is not yet
  verified — movement per mouse delta is small and eased.
- **Crane input path (in-level).** `DAT_0066ae31==0` and `DAT_0066b594==1` after `FUN_00447700` → `Mousec.cpp`
  `FUN_0043b340` reads **DirectInput** `GetDeviceState` (`FUN_004594b0` → `FUN_00459660`, 16-byte `DIMOUSESTATE`
  `lX`/`lY` into mouse object words `[8]`/`[9]`). Menu / F8 “cursor mode” uses `GetCursorPos` when `DAT_0066ae31!=0`.
  Scroll applies in `FUN_00447bf0` as `(char)param_3[8]` per frame (±127 clamp). Pre-fix: 1 px host delta ≈ 0.35 px
  world scroll on a +227 px jump (`build/smoke/j0` vs `j1`); `SetCursorPos` via `plat_warp_mouse` had been emitting
  bogus `DIMOFS` deltas. **Fix:** `plat_warp_mouse` no longer pushes relative events; `--mouse-gain X[,Y]` (default **3.3,7.0**)
  scales relative `GetDeviceState` `lX`/`lY` and `DIMOFS_X/Y` only, with per-axis remainder so one frame never exceeds ±127.
  Smoke: `build/smoke/gain_{0,1,2}.png` — 8×10 px left after GO yields ~80 px correlated terrain shift (`gain_0`→`gain_1`);
  `rdown`/`rup` at 2342 (see `gain_2`).
- **Android touch (gameplay-m3).** `platform/touch.c`: trackpad crane, long-press drag (menu ball), short tap click,
  second-finger right click, letterbox UI (MAGNET/ATTACK/C/V/TAB/MENU). Unit tests: `test_touch`, `test_mouse_gain`.
- **Sound (gameplay-m3).** `audio/mixer.c` plays Miles samples (16-bit mono from `tankdata.bin`), WAV streams and CD
  music cut from the MDF (`tools/mds_tracks.py`; track table offset in `.mds` is absolute). Pitfalls found: the game
  calls `AIL_startup` twice (never reset there); `AIL_waveOutOpen` must return 0 even without a device or the game
  disables sound; clock mode must count frames, not ms; the render callback must never `fclose` the CD file.
- **Training Level 1 by the Jev agent.** Magnet pickup works right after GO (the game's own tutorial says so). The
  panel icon sticks to the last hovered object; only the orange hover name proves the crane is over it now.
