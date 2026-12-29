# RDR Easy Gambling (`RDR.EasyGambling.asi`)

Standalone `.asi` plugin (no ScriptHookRDR dependency) for **Red Dead Redemption (PC - Singleplayer)** that displays a clean overlay during gambling minigames to help unlock outfit scraps and challenges without tedious grinding.

## Supported Minigames

- **Poker (Texas Hold'em)**:
  - Reveals every opponent's hole cards with custom vector-rendered suits and ranks.
  - Resolves real localized NPC character names directly from RDR1's in-memory `StringTable` (such as Herbert Moon, Landon Ricketts, Lewis Shelton, etc.), chip counts, folded status, and active turn highlighting.
  - Evaluates Texas Hold'em hands automatically (`One Pair`, `Two Pair`, `Three of a Kind`, `Straight`, `Flush`, `Full House`, etc.) with clear `LOSES TO YOU` / `TIES YOU` / `BEATS YOU` badges against every active opponent.
  - Optional deck peek (`F6`) to preview upcoming Flop, Turn, and River community cards before they are dealt, automatically projecting each player's final 7-card River hand and outcome from Pre-Flop.
- **Blackjack**:
  - Reveals the dealer's face-down hole card and exact hand total (including soft Aces, Blackjack, and Bust).
  - Evaluates your hand (and split hands) with clear live outcome comparison against the dealer.
  - Optional full-table oracle (`F6`): simulates RDR1's exact deterministic NPC AI and dealer rules (`<= 16` hits, `>= 17` stands) to preview your upcoming starting hand and optimal bet (`BET MAX` vs `BET MIN`) before betting, lock the next 5 deck cards to your exact turn regardless of preceding NPCs, and recommend the exact winning move (`STAND`, `HIT`, `DOUBLE`, `SPLIT`, or `INSURANCE`).
- **Liar's Dice**:
  - Reveals every seated opponent's hidden dice cup with custom vector-rendered dice pips (`1` through `6`) and real localized NPC character names.
  - Displays exact per-face counts across the entire table, highlighting the currently bid face.
  - Automatically classifies the active bid as `BLUFF! CALL BLUFF`, `EXACT! CALL SPOT ON`, or `TRUE - RAISE THE BID`.
- **Five Finger Fillet**:
  - Live teleprompter reading RDR1's exact bet-tier finger button sequence, dynamically displaying your live configured PC keybinds or gamepad buttons (`A/B/X/Y`) with the current key highlighted alongside the next 5 upcoming keys, lap progress, and round timer bar.
  - Optional device-agnostic **Auto-Press** assisted rhythm checkbox right inside the overlay (`F6`) using native RDR1 action injection, automatically reset when leaving the table.
- **Horseshoes**:
  - Precision horizontal stake-alignment level (`0.0°` green center line), enlarged ballistic Ringer release meter calibrated from live stake distance and arm swing velocity, live score, and closest horseshoe distances in cm.
  - Optional device-agnostic **Auto-Release** checkbox right inside the overlay (`F6`) that waits for a full backswing + forward throw momentum and triggers native `@HORSESHOES.RELEASE` on the exact ballistic Ringer sweet spot.
- **Arm Wrestling**:
  - Live tactical overlay showing arm pin progress, your stamina vs the hidden opponent stamina, and real-time opponent strain phase (`OPPONENT PUSHING` vs `OPPONENT TIRED`).
  - Optional device-agnostic **Auto-Wrestle** checkbox right inside the overlay (`F6`) that automatically holds to defend/save stamina when the opponent pushes and pulses `@ARM_WRESTLING.WRESTLE` / `@ARM_WRESTLING.SLAM` when an opening appears.

## Shared Features

- **Strict JSON localization (i18n)** loading strings directly from `RDR.EasyGambling\lang\<locale>.json` (`en_US.json` and `pt_BR.json` included).
- **Strict JSON theming** loading colors (`#RRGGBB`, `#AARRGGBB`, `rgb(...)`, `rgba(...)`) directly from `RDR.EasyGambling\themes\<theme>.json` (`neutral.json` and `saloon.json` included).
- **Per-minigame toggles** via `[Games]` in `RDR.EasyGambling.ini` (`EnablePoker`, `EnableBlackjack`, `EnableLiarsDice`, `EnableFiveFingerFillet`, `EnableHorseshoes`, `EnableArmWrestling`).

---

## Installation

1. Make sure you have an **ASI Loader** installed in the game directory (for example, `bink2w64.dll` ASI Loader or `dinput8.dll` from [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)).
2. Download `RDR.EasyGambling-windows-x64.zip` from the [Releases](https://github.com/leonardokr/rdr-easy-gambling-mod/releases) page and extract its contents directly into your Red Dead Redemption root folder alongside `RDR.exe`:
   ```
   C:\Program Files (x86)\Steam\steamapps\common\Red Dead Redemption\
   ├── RDR.EasyGambling.asi
   ├── RDR.EasyGambling.ini
   └── RDR.EasyGambling\
       ├── lang\
       │   ├── en_US.json
       │   └── pt_BR.json
       └── themes\
           ├── neutral.json
           └── saloon.json
   ```
3. Launch the game and sit down at a supported table. The overlay appears automatically when seated and hides automatically when you leave the table or Alt-Tab out of the game.

---

## Controls, Configuration, Localization & Themes

- **`F5`**: Show or hide the overlay.
- **`F6`**: Context-sensitive toggle — peek upcoming cards in Poker / Blackjack, or toggle the **Auto-Press** / **Auto-Release** checkbox in Five Finger Fillet / Horseshoes.

On first launch, the plugin generates `RDR.EasyGambling.ini` next to `RDR.EasyGambling.asi`.

- **Language (`Language=en_US`)**: Loads `RDR.EasyGambling\lang\<Language>.json` (`en_US`, `pt_BR`, or any custom `<locale>.json`). Missing keys render explicitly as `[MISSING: <key>]`.
- **Theme (`Theme=neutral`)**: Loads `RDR.EasyGambling\themes\<Theme>.json` (`neutral`, `saloon`, or any custom `<theme>.json`). Colors accept `#RRGGBB`, `#AARRGGBB`, `rgb(r, g, b)`, or `rgba(r, g, b, a)` (alpha as `0..255` or `0.0..1.0`).
- **Strict validation**: If a configured locale or theme file is missing, malformed, or missing a required color key, the plugin logs the exact diagnostic to `RDR.EasyGambling.log` and displays an error banner on the overlay instead of silently falling back.
- **Layout**: Anchor position (`top-left` by default, or `top-right`, `bottom-left`, `bottom-right`), UI scale, margins, and hotkey virtual-key codes are configurable in `RDR.EasyGambling.ini`.

---

## Building from Source

Requires **Visual Studio 2022** (C++ Desktop / Build Tools) and **CMake**:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The compiled plugin along with `RDR.EasyGambling\lang\` and `RDR.EasyGambling\themes\` are output to `build\Release\`.

---

## Architecture Overview

- `src/core/`: Shared RAGE engine reader (`RdrEngine`), native live keybind/controller reader and action injector (`RdrInput`), click-through GDI+ layered overlay host (`OverlayHost`), shared vector drawing primitives (`DrawPrimitives`), strict JSON `I18n` and `Theme` loaders, INI configuration, and the `IGamblingGame` module interface.
- `src/games/poker/`: Self-contained `poker01` reader, 2-to-7 card evaluator, and panel renderer.
- `src/games/blackjack/`: Self-contained `blackjack01` reader, full-table deterministic oracle simulator, and panel renderer.
- `src/games/liars_dice/`: Self-contained `liarsdice` reader, table dice counter and bid classifier, and panel renderer.
- `src/games/five_finger_fillet/`: Self-contained Five Finger Fillet sequence reader, teleprompter renderer, and native assisted rhythm driver.
- `src/games/horseshoes/`: Self-contained Horseshoes alignment/ballistic Ringer solver, live meter renderer, and native auto-release driver.
- `src/games/arm_wrestling/`: Self-contained Arm Wrestling stamina/phase reader, tactical panel renderer, and native hold/push/slam driver.
- Uses unique `.text` AOB signatures for `rage::scrThread::sm_Threads`, actor handle/enum tables, and `g_StringTableManager`, reading memory purely read-only under SEH (`__try`/`__except`) with runtime structural validation.
- Renders a click-through square-cornered layered window using `UpdateLayeredWindow` and GDI+ so it does not interfere with DirectX 12, DLSS/FSR, Frame Generation, HDR, or Steam/Social Club overlays.
