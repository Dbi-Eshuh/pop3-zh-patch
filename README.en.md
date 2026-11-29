# Prince of Persia: The Two Thrones — Simplified Chinese Localization Patch (波斯王子3：王者无双 汉化补丁)

[简体中文](README.md) | [English](README.en.md)

A fan-made Simplified Chinese localization patch and widescreen UI fix for the PC Windows edition of **Prince of Persia: The Two Thrones** (《波斯王子3：王者无双》 / 《波斯王子3：双刃王座》, supporting Steam, Ubisoft Connect / Uplay, GOG, and Retail DVD editions).

📥 **Download Patch**: Grab the latest `pop3-zh-patch.zip` from the [**GitHub Releases page**](https://github.com/Dbi-Eshuh/pop3-zh-patch/releases/latest), extract it, and run `汉化安装器.exe`.

Hope this helps everyone who wants to revisit this classic in Chinese.

![Main Menu In-Game Screenshot](docs/images/main-menu.jpg)

---

## In-Game Screenshots & Key Features

### 1. Unobtrusive Bilingual Subtitles

- **Clean, Box-Free Rendering**: Subtitles are drawn without heavy black background boxes, relying instead on tight, proportional drop shadows so the game's atmosphere and cinematography remain unobstructed.
- **Warm Sand-Gold Speaker Labels & Bilingual Cues**: Displays Simplified Chinese on top and the original English line below (at a 2:3 size ratio) while keeping the original English voice acting intact. Speaker names are highlighted in warm sand-gold (`凯琳娜：...`, `王子：...`), switching per sentence in multi-speaker tracks.
- **Engine-Synchronized Timing**: Gameplay subtitles read the DARE audio engine's internal playback clock directly (staying in sync across pauses, restarts, and Sands of Time rewinds). Cutscene subtitles hook into Bink video decoding and composite directly into the video frame buffer.

| Gameplay Bilingual Subtitles (3.3% Default Size) | Bink Cutscene Bilingual Subtitles (4.5% Default Size) |
| :---: | :---: |
| ![Gameplay Subtitles](docs/images/gameplay-subtitle.jpg) | ![Cutscene Subtitles](docs/images/cutscene-subtitle.jpg) |

---

### 2. Automatic Tutorial Prompt Avoidance

Detects the visible bounds of native on-screen tutorial prompts in real time and smoothly shifts gameplay subtitles upward so they never overlap with control instructions.

| Wall-Run Tutorial Avoidance (Dynamic Mouse Label `[右键]`) | Column-Grab Tutorial Avoidance (Native Key Label `[SPACE]`) |
| :---: | :---: |
| ![Wall-Run Tutorial Avoidance](docs/images/tutorial-avoidance-wallrun.jpg) | ![Column Tutorial Avoidance](docs/images/tutorial-avoidance-column.jpg) |

---

### 3. Faithful Typography, Combo Lists & Native Widescreen UI

- **Classical Serif Typography**: Uses **Noto Serif SC** packed directly into the Magma engine's native MFT bitmap font format, with weights tuned per font size (Regular 400 for 24px body text, Light 300 for 54px headings) to match the game's Babylonian aesthetic.
- **Preserved Symbols & Dynamic Keybindings**: All 188 original Western glyphs, symbols, and dynamic input icons are preserved alongside Chinese characters. Combo lists and tutorials use natural Chinese mouse labels (`[左键]`, `[右键]`, `[中键]`) while dynamically reflecting the player's actual key bindings.
- **Proportional Widescreen UI Layout**: Automatically reflows native menus, save/load screens, settings, and confirmation dialogs for **16:9** and **16:10** resolutions without stretching 4:3 widgets.

| Combo List (Dynamic Input Alignment) | Keyboard & Mouse Controls (Localized Actions + Native Keys) |
| :---: | :---: |
| ![Combo List](docs/images/combo-list.jpg) | ![Keyboard Controls](docs/images/controls-keyboard.jpg) |
| **Save Game Screen (Widescreen Column Layout)** | **PC Confirmation Dialogs (UTF-16 & ANSI Dual-Path Hooks)** |
| ![Save Game](docs/images/save-game.jpg) | ![Confirmation Dialog](docs/images/confirm-dialog.jpg) |

---

## Localization Coverage

| Category | Scope & Details |
| --- | --- |
| **Menus, Tutorials & Combos** | **445 translations across 1,086 locations** in 41 `Menu/ENGLISH/*.mgb` files, covering main/pause menus, tutorials, and full combo lists for both the Prince and Dark Prince. |
| **PC Dialogs & Action Labels** | **26 PC action names**, **12 mouse button labels**, and **82 fields across 30 PC confirmation/error dialogs** (resolution countdown, quit confirmation, save prompts, key conflicts). |
| **Gameplay & Cutscene Subtitles** | **1,019 bilingual cues across 539 gameplay voice resources** plus **75 bilingual cues across 9 Bink cutscenes** (548 tracks, 1,094 bilingual cues in total). |

---

## Installation

### Option 1: GUI Installer (Recommended)

The standalone Win32 installer leaves zero background processes after closing, checks for new **GitHub Release updates asynchronously on launch**, and includes a **live 16:9 / 16:10 / 4:3 subtitle previewer rendered over a real in-game scene**.

![Installer GUI](docs/images/installer-ui.jpg)

1. **Extract** the entire `pop3-zh-patch.zip` archive into a folder (keep `汉化安装器.exe`, `install.ps1`, `manifest.json`, and `payload/` together).
2. Make sure the game is closed, then run **`汉化安装器.exe`**.
3. **Select Game Directory**: The installer automatically locates *Prince of Persia: The Two Thrones* across **Steam**, **Ubisoft Connect**, and **GOG** libraries, or you can click **选择文件夹…** (Browse Folder) to select the folder containing `POP3.EXE`.
4. **Customize Display & Subtitles**:
   - Optionally check **无边框窗口化运行** (Borderless Windowed Mode) or leave it unchecked for default fullscreen.
   - Adjust subtitle font size and bottom distance (pre-configured to the recommended `3.3 / 3` and `4.5 / 3`) while watching the live in-game preview on the right.
5. Click **安装汉化** (Install Patch, or **更新汉化 / 保存设置** if already installed). Once finished, close the installer and launch the game normally.

### Option 2: Command-Line Installation

You can also deploy or configure the patch via PowerShell from the extracted directory:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\install.ps1 -GameDir "D:\Games\Prince of Persia Two Thrones" -Borderless 0
```

| Parameter | Description |
| --- | --- |
| `-GameDir` | Required path to the directory containing `POP3.EXE` |
| `-Borderless 0` / `1` | `0` for native display mode, `1` for centered borderless window; omit to keep current setting |
| `-DialogueSize 3.3` | Gameplay Chinese font height as `%` of screen height (`0.5`–`8.0`, default `3.3`) |
| `-DialogueBottom 3` | Gameplay subtitle bottom distance as `%` of screen height (`0`–`90`, default `3`) |
| `-MovieSize 4.5` | Cutscene subtitle font height as `%` of frame height (`0.5`–`8.0`, default `4.5`) |
| `-MovieBottom 3` | Cutscene subtitle bottom distance as `%` of frame height (`0`–`90`, default `3`) |
| `-Restore` | Uninstall the patch and restore the original backed-up files |

### Upgrading & Uninstalling

- **Upgrade / Update Settings**: Close the game, open the installer, and click **更新汉化 / 保存设置** on the same directory. Your original pre-patch backup is preserved across updates.
- **Uninstall / Restore**: Close the game, select the game directory in the installer, and click **卸载并还原原版** (Uninstall & Restore Original). Note that deleting `d3d9.dll` alone is not enough because menu and font files in `Menu/ENGLISH` also need to be restored from `pop3zh\patch-backup`.
- **Clean Footprint**: On-disk `POP3.EXE`, `pop3.bf`, `POPData.bf`, `Hardware.ini`, and player save files are never modified.

---

## How It Works Under the Hood

```mermaid
flowchart LR
    T[Chinese UI Translations] --> M[In-place MGB String Replacement]
    F[Original 188 Glyphs + Noto Serif SC] --> U[MFT Font & Texture Repacking]
    M --> N[Native Menus · Tutorials · Combo Lists]
    U --> N
    V[DARE Voice ID & Playback Clock] --> G[Gameplay Bilingual Subtitles]
    B[Bink Frame Buffer Compositing] --> C[Cutscene Bilingual Subtitles]
```

1. **In-Place MGB String Replacement (`pop3-zh/tools/build_ui_text.py`)**: Replaces length-prefixed UTF-16LE strings in `Menu/ENGLISH/*.mgb` and pads remaining bytes with `NUL` so file sizes and subsequent resource offsets never shift. Validates `%d` format tokens and per-line button markers in multiline combo tables.
2. **MFT Font Repacking (`pop3-zh/tools/build_ui_fonts.py`)**: Parses the engine's MFT bitmap fonts, preserves all 188 original Western glyphs and input icons, adds required Chinese glyphs from Noto Serif SC, and repacks them into the three native texture pages. At runtime, the proxy matches the original DXT5 font textures via FNV-1a content hashes and swaps in the high-resolution pages, while patching a 1-byte UTF-16 truncation instruction (`movzx eax, bl` -> `movzx eax, bx`) in memory so Chinese characters are never misidentified as controller icons.
3. **Direct3D 9 Runtime Proxy (`pop3-zh/src/d3d9-proxy/`)**: Compiled as `d3d9.dll` to handle font texture substitution, DARE audio clock hooks, Bink video frame compositing, 16:9 / 16:10 native UI geometry reflow, and 74 UTF-16/ANSI PC dialog hooks, while saving and restoring D3D9 render states around caption drawing.
4. **Native Win32 Installer (`pop3-zh/src/installer/`)**: Embeds an in-game screenshot backdrop and shares `caption_geometry.h` with the proxy DLL for accurate live previewing, while verifying SHA-256 hashes of `POP3.EXE` and original menu resources before installation.

---

## Compatibility & Notes

- **Universal PC Edition Support (Steam / Ubisoft Connect / GOG / Retail DVD)**:
  - **Primary Verified Build**: Steam Windows edition (`POP3.EXE` SHA-256: `febbabb37d355ebbe51c4e8cd4172ad825870c759b529421f361a13339aa0941`).
  - **Dynamic Pattern-Scanning & Unpacked-Stage Hook Architecture**: Because Steam, Ubisoft Connect, and GOG builds are all derived from the PC retail DVD release (differing mainly in platform DRM wrappers or minor patches), `d3d9.dll` includes a full PE byte-pattern scanner (`pe_scanner.h`) with two-stage initialization (`Direct3DCreate9` + `CreateDevice` lazy retry after wrapper unpacking). Even when executable offsets or filenames differ, it dynamically locates and hooks the UTF-16 symbol decoder fix, DARE audio clocks, Bink cutscenes, tutorial text bounds, PC dialogs/key labels, and 16:9/16:10 widescreen UI layout while backing up your original files for 1-click restoration.
- **Graphics Tip**: In the base game on modern GPUs, setting Special Effects to "Low" can cause green shadow artifacts; setting **Special Effects to High** is recommended.
- **Feedback**: Issues and pull requests for translation refinements, layout edge cases, or bug reports (ideally with screenshots) are warmly welcome!

---

## Repository Structure

| Path | Description |
| --- | --- |
| [`pop3-zh/src/d3d9-proxy/`](pop3-zh/src/d3d9-proxy/) | D3D9 proxy source (subtitle rendering, font hooks, key labels, widescreen UI reflow) |
| [`pop3-zh/src/installer/`](pop3-zh/src/installer/) | Native Win32 installer and live in-game subtitle previewer source |
| [`pop3-zh/tools/build_ui_text.py`](pop3-zh/tools/build_ui_text.py) | MGB in-place string replacement and token validator |
| [`pop3-zh/tools/build_ui_fonts.py`](pop3-zh/tools/build_ui_fonts.py) | MFT Chinese font builder and texture page repacker |
| [`pop3-zh/data/ui/`](pop3-zh/data/ui/) | Chinese translation dictionaries for menus, tutorials, combos, PC actions, and dialogs |
| [`pop3-zh/docs/`](pop3-zh/docs/) | Reverse-engineering notes, font format documentation, and technical notes |
| [`docs/images/`](docs/images/) | In-game localization screenshots |
| [`install.ps1`](install.ps1) | Package verification, backup, configuration, and restoration script |

---

## License & Disclaimer

- **Free & Non-Commercial**: Created out of love for the game and shared freely for players and localization enthusiasts. Commercial redistribution, paid downloads, or ad-bundling of this patch or its source code is strictly prohibited.
- **Third-Party Fonts**: Noto Serif SC is used under the [SIL Open Font License 1.1](payload/pop3zh/OFL-NotoSerifSC.txt).
- **Trademarks & Copyright**: *Prince of Persia: The Two Thrones* and all original game code, text, audio, and assets are the property of **Ubisoft** and their respective owners. This is an unofficial fan project not affiliated with or endorsed by Ubisoft, and does not include the base game.
