# Testing

The computer may be in use, and the game may be open, while someone works on the project. So everything goes through
`tools/dev.ps1`, which opens no window, makes no sound, leaves the mouse alone and runs with low priority:

```powershell
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 build
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 test
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 run Ascent <folder for the results>
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 publish
```

## C++ safety in GitHub Actions

The separate `C++ safety` workflow runs on branch pushes, pull requests and manual dispatch.
It needs no installation, keys or extracted game data. It does not launch the game.

| Job | Coverage |
| --- | --- |
| MSVC AddressSanitizer | Builds x64 with Ninja in `build-asan` using `RelWithDebInfo`, `/fsanitize=address` and non-incremental linking. Runs CTest with the MSVC runtime on PATH. The ordinary Release and packaging commands are unchanged. |
| Linux ThreadSanitizer | Runs `skin_collection` and `load_ownership` with Clang 22. These include the asynchronous job slot, collision preparation, map parts and navigation snapshot. |
| Clang Thread Safety Analysis | Checks annotated shader and banner caches with Visual Studio's clang-cl and the Windows SDK. Guarded access violations fail the job. |
| Clang Lifetime Safety | Checks portable translation units and tests with Clang 23. The workflow lists the exact files and warning groups. |

Clang 23 reports three strict invalidation warnings for references to vector objects. The lambda in
`World::through` captures the vector itself. In `readMaterials`, both loops obtain iterators after the corresponding
`resize`. No references to elements survive those operations. For these two translation units, the core
`-Wlifetime-safety-permissive` group, dangling and stack-return warnings fail CI, and strict diagnostics remain
visible for review. The other selected units enforce the entire `-Wlifetime-safety` group.

`map_file` reads a synthetic binary mesh. `banner_cache` loads a synthetic one-pixel texture on D3D11 WARP
while refreshing the list. The older `kill_banner` test exits early without extracted banners.
WARP tests exercise software device paths. They cannot establish hardware frame pacing, visual parity or GPU speed.
Sanitizers only observe executed paths, and static checks depend on code coverage and annotations.

## Two copies

| | Played | Worked on |
| --- | --- | --- |
| Application | `play/`, opened by the `ValEngine.exe` outside it | `build/Release/` |
| Data | `data/` | `build/data/` |
| Beatmaps | `beatmaps/` | `build/beatmaps/` |
| Drills | `drills/` | `build/drills/` |

The played copy may live in a folder of its own, with only what the game needs: `local/play-folder.txt` has its path in the first line.
Then the left column is in that folder, `dev.ps1` publishes there, with that `ValEngine.exe`, the key and the mappings, and the one of
the project opens that one. Without the file, everything is in the project. What the person makes (settings, drills, beatmaps, skins in
use) only exists there: never delete it. Copies between the two take almost no space, and deleting on one side leaves the other as it is.

- `dev.ps1 data` creates `build/data`, or brings what is new from `data`. It takes almost no space. **Extract to `build/data`, never
  to `data`**; to undo an experiment, delete its file there and run it again.
- `dev.ps1 publish` delivers the build and the data that changed, with a new version, which shows in the corner of the screen. It
  comes from `VERSION`, and the third and the last numbers go up by themselves; a new feature raises the second by hand. The open game shows a notice and an
  update button in the Esc menu, which reopens it on the same map with the new version; opening the game again does the same.
  Until then the person keeps playing the previous version. Publish only when the whole project works.
- Never close a game you did not open, and never open one without `--test`.
- For two tasks at the same time, give each a build folder: `$env:VAL_BUILD = 'build/<task>'`.

## Test mode

`dev.ps1 run <map> <folder> [fps] [menu 0|1]` plays by itself for a few seconds, unseen, and writes images and measurements to the
folder. It is `ValEngine.exe --test <folder> <fps> <menu> [map]` underneath. These variables change what it does:

| Variable | Effect |
| --- | --- |
| `VAL_LANGUAGE` | The language, such as `pt-BR`, `es`, `fr` or `zh-CN`. Unset, `en-US` or unsupported values select English. Tests ignore saved preferences. |
| `VAL_SHOW` | `1` shows the window and lets the sound out, with `VAL_VOLUME`. Only when the person asks to watch |
| `VAL_TIME`, `VAL_DT` | seconds until the capture; fixed step, for runs that repeat exactly |
| `VAL_WEAPON`, `VAL_SKIN`, `VAL_REQUEST`, `VAL_SWAP` | weapon; skin file; skin by name; weapon to change to at 1 s |
| `VAL_PIECES` | `1 2`: the second grip and the third side piece, instead of the roll, in the skins with pieces that vary (Recon, Phaseguard). With `VAL_SKIN`, the file says the grip |
| `VAL_HANDS` | agent of the player: hands and steps |
| `VAL_LEFT` | `1` the left hand holds the weapons, `0` the right one |
| `VAL_ACTION` | `shoot`, `shootaiming`, `shootalt`, `shootrelease`, `shootandequip`, `aim`, `aimshoot`, `shootaim`, `reload`, `reloadempty`, `inspect`, `cutaim`, `cutshot`, `twothenalt` (two quick shots and the alternate fire), `hunt` (aims at the nearest bot) |
| `VAL_THEN` | actions in sequence: `inspect 1.5 reload 6` |
| `VAL_STRIP` | frames of an action at exact instants: `equip 0.1 0.3 0.5`. With `time` in the place of the action, seconds since the start, to use with `VAL_KEYS` |
| `VAL_SHOT` | instant of the shot of `cutshot` |
| `VAL_DIE` | the player falls dead at this second, from a shot in front, and stays on the ground without the image going black or the player coming back (in a drill, its rounds still bring the player back). `body_gun` in `measurement.txt` says whether the weapon of the body has its skin. With `VAL_STRIP="time ..."`, frames of the fall |
| `VAL_KEYS`, `VAL_MOUSE`, `VAL_MOVE` | fake keys (`code from until ...`; 256 and 257, the wheel up and down, jump, or change the weapon with `VAL_WHEEL=1`); mouse counts at 2 s (`across down`); turn and walk |
| `VAL_SETUP` | `1`: reads what is missing before opening the map, as outside the tests; an image every 5 s (`setup0`...). With a `--map` in an empty folder it is the first installation |
| `VAL_BOTS`, `VAL_BOTS_MODE` | how many (on Ascent without a drill they appear around the player, only in tests); letters: `0`-`4` mode, `a` they shoot, `b` kill banner off, `c` hitboxes, `g` crouched, `h` HUD off, `m` chat off, `p` near, `s` no outline, `x` mode 1 |
| `VAL_BOTS_GUN` | weapons of the bots, in order: `Ghost Odin` |
| `VAL_BOTS_RELOAD` | the bots stay at this second of the reload |
| `VAL_AGENT` | every bot is this agent |
| `VAL_EYE` | fixed study camera: `x y z yaw tilt`; or in front of the first bot: `bot <distance> <degrees to its side>` |
| `VAL_TOUR` | how many views of the map to save (`q0`, `q1`…), from places one walks to and always the same ones, with where each was in `tour.txt`. With `VAL_VIEW=12` the scenery is drawn with our own formula instead of the programs of the game: comparing both tours shows what a program changed |
| `VAL_TAB`, `VAL_SUBTAB`, `VAL_COLLECTION` | page of the menu, from 0; tab inside it; weapon, `Knife` or `Agent` to open in the Collection (page 1), or `Vandal/<file of a skin>` |
| `VAL_SKIN_SEARCH` | Search the selected weapon’s locally read skin names. Use a substring from its `.skins` file with `VAL_TAB=1` and `VAL_COLLECTION` set to that weapon. |
| `VAL_RESOLUTION`, `VAL_TRUE_STRETCH`, `VAL_RENDER_SCALE` | `1440 1080`; `1` stretches the world too; in %. With a resolution, `VAL_CLICKS` is in its pixels |
| `VAL_SHOP`, `VAL_FULLSCREEN`, `VAL_CROSSHAIR`, `VAL_TOGGLE`, `VAL_VOLUME`, `VAL_BLOOD`, `VAL_VOICES`, `VAL_TRACERS`, `VAL_BLOOM`, `VAL_NOFX` | interface, sound and image |
| `VAL_SHOOTING_ERROR` | Shooting Error of Video > Stats: `1` text, in the line of the stats, `2` graph, `3` both |
| `VAL_SONG`, `VAL_SONG_FROM`, `VAL_EDITOR`, `VAL_NEW_SONG` | rhythm mode: beatmap to open, with its full path; second where it starts; `1` with the menu open shows the editor, and `VAL_NEW_SONG=1` makes it place the first orbs, which are saved in the file. `VAL_ACTION=hunt` plays the song |
| `VAL_DEATHMATCH` | plays the deathmatch of the map, with this number of kills as the goal and, after it, the rank of the bots (`40 8`, from 0 to 8) |
| `VAL_DRILL` | name of a file of `build/drills`, without extension: plays it on the map; with `VAL_EDITOR=1`, opens it in the editor, from `VAL_EYE`. Needs `VAL_BOTS` to show anybody |
| `VAL_CLIPBOARD` | what the clipboard has when the test starts: a drill code, a crosshair code. The one of the computer is not touched |
| `VAL_SONG_VIDEO` | `1` shows the video of the song, in the game and in the editor; without it, the map |
| `VAL_UPDATE` | `1` with the menu open presses the update button at 2 s. Only in a separate copy of the project |
| `VAL_UPDATE_FROM` | `http://127.0.0.1:<port>` in the place of the releases of GitHub, with `/latest/download/update.txt` and `/download/v<version>/`. Only when the game is in a folder called `play` |
| `VAL_REFRESH` | `1` reads again the old files of `build/data`, which the tests leave alone |
| `VAL_CLICKS` | mouse over the menus: `button from until x0 y0 x1 y1 ...`. Button `2` is the wheel: `2 from until x y notches alt`. `menu.txt` has the sounds asked for, by their number in `HudArt::Sounds`, and how loud they got. What is chosen is kept in `settings.ini`, in the folder of the results |
| `VAL_MATCH`, `VAL_KILLS` | match state (`m` MVP, `u` last kill, `l` kills loop from 1 to 5, other: started) and kills, for skins that react |
| `VAL_HEAR` | `ahead right behind left above below turn`: the step of a bot five meters away, from each side in turn, always the same one; in `turn` the head goes around once while it sounds. `hear.wav` has the left and right output, at full volume and without letting it out, and `hear.txt` the second of each step and whether HRTF worked. Without `VAL_DT` |
| `VAL_VOLUMES` | `<sound effects> <voice-over>`, from 0 to 1, on top of `VAL_VOLUME` |
| `VAL_HRTF`, `VAL_SPEAKERS` | `1` turns the HRTF on; `1` is mono |
| `VAL_BULLETS` | bullets in the magazine when `VAL_STRIP` starts |
| `VAL_LIFE` | life of the player, kept the whole time: of 150, with the armor |
| `VAL_VARIANT` | variant the player starts with, for skins that swap it (ORA) |
| `VAL_VIEW`, `VAL_PIECE`, `VAL_ROLL` | study: raw data of the scene, a single piece of the model, fixed roll of the effects |
| `VAL_HIDDEN` | `1` also draws what is behind the walls, to compare the image and the time |
| `VAL_FX_LOG`, `VAL_FX_HIDE` | study: writes to that file which particles are drawn; does not draw the particles whose name (`action|effect|emitter#number|`) contains that text, or draws only those with a `!` before it |
| `VAL_TRACE` | pose of every frame in `trace.txt` |

`chat.txt`, in the folder of the results, has what the chat said.

## Frame timing (schema 2)

`measurement.txt` keeps its existing field names, with additional `timing_schema 2` fields. `measured` and `worst1%` are based on
actual wall-clock start-to-start intervals over the whole run (mean FPS and reciprocal nearest-rank p99, respectively), not on `VAL_DT`.
`longest_frame_ms` is the maximum interval for frames starting after one second of **scenario** time. All `wall_*` measurements are
unclamped; `warm_wall_*` and the other `warm_*` fields omit frames started during that first scenario second. A fixed `VAL_DT` still
controls the scenario exactly as before; it can change which frames enter the warm window, and is for functional repeats rather than a
performance baseline. `n/a` means no valid sample existed. `draw_cpu_ms` remains the latest render CPU timing, now including the final
stretch blit. `calls`/`pieces` remain the scene counters, not a count of all renderer passes or unique objects.

`frame_times.csv` contains the frame ID, warm flag, raw wall interval, clamped simulation step, CPU game/input, UI build, render submit
(including the stretch blit), Present call and **next** limiter wait. The measured interval starts before message processing and ends at
the next frame's start after the limiter. There is no interval for the final rendered frame because there is no subsequent start; the
final screenshot and output writing do not count as an interval. `VAL_STRIP` captures during the run, so such intervals can include a
blocking readback; use an ordinary run without it or `VAL_TRACE` for performance comparisons. CPU and GPU stages overlap: do not add them.

`gpu_times.csv` has one result per attempted frame, with original and observed frame IDs and status. Queries are polled at the next frame
starts without flushing/waiting, so delayed results still belong to the frame that issued them. The final pending snapshot says which
queries were not observed ready at the cutoff; it is not a GPU stall or zero. `unavailable` means no free slot/device, `failed` means a
query API failed, `disjoint` means timestamp clock invalidation, and `invalid` means an unusable frequency/order. Only `valid` samples
participate in timing distributions. This GPU scope covers world rendering, ImGui rendering and the final stretch blit. It excludes
work submitted before the timer, such as GPU uploads and the rhythm editor's first still-image render, as well as display scanout.
CPU Present is measured separately. Both CSV files are written at normal completion or an in-app timeout, not during measured
intervals. On timeout `measurement.txt` retains its leading `ERROR gave up after ...` line and appends the available timing summary;
no extra screenshot or forced GPU query waits are performed. An external process kill cannot guarantee a final report.

## Language, mixer and dropped-magazine regression checks

The Windows checks use synthetic files and geometry; no game installation is needed for them. The catalogue audit rejects duplicate keys, missing literal lookups and damaged text. The locale, UTF-8, crosshair and drill-code tests cover saved preferences, Cyrillic names, sharing and Unicode paths. The audio tests cover mute, low gain and category isolation. The magazine tests cover floors, steps, slopes, wall contacts and long frames.

The HUD font test bakes every Russian letter in each menu face, including Ё/ё. Native glyphs take precedence, and missing Cyrillic uses the existing Windows fonts nearest in style (DIN-like body text, appropriate weights, and condensed bold headings), with sizes aligned to the Latin cap heights. The standard symbol and Unicode name fallbacks remain in place. No additional font files are distributed with ValEngine.

Audio gain staging: the source-event guard measures maximum sample peak and sliding 20 ms RMS on the loudest source variations while loading. An event-level overlap estimate includes authored gain, delay, pitch range and repetition; it applies a single downward-only trim to all layers, before category gain and distance. Handling, impacts and general spatial cues have separate ceilings; quiet cues are not raised, narration and intentional inspection music keep their authored balance. These are sample-domain engineering targets, not LUFS, SPL or a guaranteed true-peak measurement; many independent events, runtime shape changes, filtering and resampling can still add peaks.

The final sample-peak guard before overall gain uses the existing Windows SDK's [CXAPOBase](https://learn.microsoft.com/windows/win32/xaudio2/how-to--create-an-xapo). The previous mastering XAPOFX probe on Windows showed an input peak of 0.05 becoming 0.3009 and 0.20 becoming 0.6727; its initial Loudness was 1000 even when CreateFX received 1. Explicit Loudness=1 attenuated the whole signal to nearly silence. This is not a transparent peak limiter. The replacement links channels, never applies upward gain, keeps idle signals below 0.98 unchanged and releases temporary peak reduction exponentially over 50 ms. No additional audio library, allocation, lock or lookahead buffer is required per processing pass. The pure C++ tests cover peak and RMS, overlap/pitch/laps, exact below-ceiling transfer, linked stereo, silence recovery, nonfinite/denormal input and buffer boundaries. A separate endpoint-free Windows job exercises the same production XAPO factory both in-place and with separate input/output buffers. The approach follows the [XAudio2 voice graph](https://learn.microsoft.com/windows/win32/xaudio2/xaudio2-voices) and the [GDC discussion of dynamic range/headroom](https://media.gdcvault.com/gdc2011/slides/tom_hays_audio_dynamicrangeand.pdf).

For a real-client smoke test, use a separate test copy so existing drills and settings remain intact:

- Start with no saved language choice on Russian and non-Russian Windows. Check the first preparation screen, then switch General → Language twice and restart. In the drill editor, save a Cyrillic name such as **Ёж у выхода**, reopen the drill, and share/import it without losing letters.
- In Play, launch free exploration and a named drill separately. Change map and side; the old selection must not launch. In the pause menu, Leave Match must return to Play without closing the application.
- Start at low system volume. In the client compare overall volume at 0, 1 and 10 percent; at 0 there should be silence, including menu clicks. Mute one category at a time; the others must remain audible. Compare near and distant game effects and left/right direction at the same master setting.
- Watch a reload while stationary and moving, on flat ground, stairs and a slope. Try a default model and a visually different skin. The released prop should not pass through the floor or appear in front of a wall. Shell casings and reload duration should be unchanged.

## Study commands

The extractor also has commands that show what is in the game files, in `tools/extractor/Study/StudyCommands.cs`. `tools/study` makes
what they print easier to read ([how to use them](NEW_AGENT.md)).

## Interface languages

The game starts in English regardless of the Windows display language. Players choose another one
in **General → Language**. Its code, such as `pt-BR`, is saved in `settings.ini` as soon as it is chosen. A missing or
unsupported value selects English. The earlier preview's explicit `language=2` selection still opens in Chinese.

Use `build\Release\ValEngine.exe --preview` for an interactive, windowed preview. It opens General and saves settings
in `preview/settings.ini` beside the executable. Esc returns to the built-in room for movement and crosshair checks.
The preview has no collection, game assets or automatic update checks. To exercise it in an unattended run,
pass `--preview` in the map position of `--test`.

To capture General without reading a game installation, run the game executable with no map in test mode.
Run the following in a new PowerShell session at the repository root after a Release build.

```powershell
$folder = New-Item -ItemType Directory -Force build/language-preview
$exe = (Resolve-Path build/Release/ValEngine.exe).Path
$env:VAL_LANGUAGE = 'zh-CN'
$env:VAL_TAB = '2'
Start-Process -FilePath $exe -ArgumentList '--test . 60 1' -WorkingDirectory $folder.FullName -WindowStyle Hidden -Wait
```

Review `build/language-preview/capture.bmp`. Repeat with `VAL_LANGUAGE` unset and verify the English labels.
Check the door prompt at one and three seconds. English should display “Available in 1 Second” and
“Available in 3 Seconds”. Switch languages and restart after a normal exit to check persistence.
The UI falls back to English if the necessary Simplified Chinese font is missing.

The [Simplified Chinese catalog](../src/game/ui/locales/zh-CN.inc) uses the displayed English text as keys.
[Translating](TRANSLATING.md) explains how to find what is missing, fill it in and add a language.

### Skin names

The base `.skins` files keep the original names and resource paths. The optional `skin-text` reader uses the
installed Simplified Chinese text pack to write local labels under `data/zh-CN/`. It matches a label to the
original colour path, independently of sort order. A file is read again when its base list timestamp changes.
These files belong only on the player's machine. Do not commit or distribute them.

Run the `skin_text` test for synthetic local names, missing or stale translations and search in both languages.
With a configured installation, use `VAL_SKIN_SEARCH` to check a substring of a local name, a variant colour,
pinyin and initials. Allow time for the first background read. Clearing the query should restore the grid and
an empty result should hide the equip action. Switching language should preserve the equipped item.
