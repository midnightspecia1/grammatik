<p align="center">
  <img src="assets/logo.png" width="128" alt="Grammatik logo">
</p>

<h1 align="center">Grammatik</h1>

<p align="center">A local, Grammarly-style grammar and style assistant. It works in any app, runs fully offline, and is built with C++ and llama.cpp.</p>

---

## Installation

Download `Grammatik-Setup-<version>.exe` from [Releases](https://github.com/midnightspecia1/grammatik/releases/latest) and run it (Windows 10/11, 64-bit). It needs no admin rights and nothing else has to be installed: llama.cpp and the Visual C++ runtime are included. Setup suggests a model that suits your computer and downloads it (3–5 GB, once).

To install without internet, put a `.gguf` model file next to the setup file; it is copied instead of downloaded.

## How it works

1. Type in any text field: a messenger, a browser, email, Notepad.
2. A badge <img src="assets/logo-64.png" width="16"> appears next to the line:
   - amber dot: checking;
   - red bubble with a number: how many suggestions were found;
   - green dot: no issues.
3. Press a hotkey or click the badge to see the suggestions, then apply or skip them with hotkeys.

| Action | Default hotkey |
|---|---|
| Show/hide suggestions | `Ctrl+Alt+G` (or click the badge) |
| Apply **all** suggestions | `Ctrl+Alt+Enter` |
| Apply the current suggestion and move to the next | `Ctrl+Alt+→` |
| Skip the current suggestion | `Ctrl+Alt+↓` |
| Rewrite the selection (or the whole field); press again for the next style | `Ctrl+Alt+R` |
| Close the popup | `Esc` |

The apply and skip hotkeys are registered only while there is something to apply, so the rest of the time they don't steal key combinations from other programs.

Edits are typed in by selecting and typing, not by replacing the whole text, so **Ctrl+Z in the app undoes them**. Rewrite styles: Formal, Casual, Friendly, Concise, Business, Clear.

Languages: English and Polish. The language is detected automatically, and the model never translates the text.

## Models

You need one GGUF model in the `models/` folder. You can download one from the tray menu: **Model → Download**.

| Model | Size | Use it for |
|---|---|---|
| **Gemma 4 E4B** (default) | 5.0 GB | Best balance: ~0.7 s per sentence even on CPU, good at both EN and PL |
| Qwen3.5 4B | 2.7 GB | Most accurate on EN, but ~3x slower |
| Gemma 4 E2B | 3.1 GB | Low-end laptops |
| Bielik 4.5B v3 | 5.0 GB | Specialized for Polish |
| Bielik 11B v3.2 | 6.7 GB | Best Polish quality, needs a GPU with 8+ GB |
| Qwen3.5 9B | 5.7 GB | Best rewrites, GPU with 8+ GB |
| Gemma 4 12B | 7.1 GB | Highest quality, GPU with 10+ GB |

CPU benchmarks (20 threads, no GPU) on the corpus in `tests/corpus`:

| Model | EN exact | PL exact | Time per sentence |
|---|---|---|---|
| Gemma 4 E4B | 13/15 | 11/13 | ~0.7–1.1 s |
| Qwen3.5 4B | 15/15 | 11/13 | ~2.4–3.3 s |

### How it saves resources

- The model loads on the first check and unloads after 10 idle minutes (`idleUnloadMinutes`).
- Inference runs on a below-normal-priority thread and uses half of the cores.
- Text is checked sentence by sentence with a cache: while you type, only the sentence you are editing goes to the model.
- A check starts 700 ms after you pause typing; stale requests are cancelled.
- The shared system prompt stays in the KV cache and isn't recomputed.
- When idle, the process barely uses the CPU: it polls UI Automation every 200 ms.

## Building

Requirements: Windows 10/11, Visual Studio 2022, CMake ≥ 3.21.

```powershell
git clone --recursive https://github.com/midnightspecia1/grammatik.git
cd grammatik
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
.\build\Release\grammatik.exe
```

GPU acceleration:

- Vulkan: `-DGRAMMATIK_VULKAN=ON`, requires Vulkan SDK 1.4+ with SPIRV-Headers.
- CUDA: `-DGRAMMATIK_CUDA=ON`, requires the CUDA Toolkit.

Without a GPU everything runs on the CPU.

### Building the installer

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build-installer.ps1
```

The result is `out\Grammatik-Setup-<version>.exe`; the version comes from `CMakeLists.txt`. The script makes a separate portable build (`-DGRAMMATIK_PORTABLE=ON`): llama.cpp picks the code for the user's CPU at startup, whereas the regular build is tuned to the CPU it was built on. Inno Setup is downloaded automatically.

To publish a release, change the version in `CMakeLists.txt`, commit, and push a matching tag (`git tag v0.2.0`, `git push origin v0.2.0`). GitHub Actions builds the installer and adds it to Releases.

### Testing without the UI

```powershell
.\build\Release\grammatik-tests.exe                                        # unit tests
.\build\Release\grammatik-cli.exe --hw                                     # hardware info and recommended model
.\build\Release\grammatik-cli.exe --models                                 # model catalog
echo "i has went home" | .\build\Release\grammatik-cli.exe -m models\gemma-4-E4B-it-Q4_K_M.gguf
echo "hey send me the file asap" | .\build\Release\grammatik-cli.exe -m models\gemma-4-E4B-it-Q4_K_M.gguf --rewrite formal
.\build\Release\grammatik-cli.exe -m models\gemma-4-E4B-it-Q4_K_M.gguf --corpus tests\corpus\pl.tsv
```

## Settings

Open `%APPDATA%\Grammatik\config.json` from the tray menu (**Settings**), then choose **Reload settings**.

```json
{
  "enabled": true,
  "modelFile": "gemma-4-E4B-it-Q4_K_M.gguf",
  "modelsDir": "",
  "gpuLayers": -1,
  "contextSize": 2048,
  "threads": 0,
  "idleUnloadMinutes": 10,
  "debounceMs": 700,
  "maxTextLength": 4000,
  "rewriteStyle": "clear",
  "hotkeys": {
    "showSuggestions": "Ctrl+Alt+G",
    "applyAll": "Ctrl+Alt+Enter",
    "applyCurrent": "Ctrl+Alt+Right",
    "skipCurrent": "Ctrl+Alt+Down",
    "rewrite": "Ctrl+Alt+R"
  },
  "ignoredApps": ["keepass.exe", "1password.exe", "bitwarden.exe", "mstsc.exe"],
  "verboseLog": false
}
```

Password fields are always skipped.

## Architecture

```
src/core/            cross-platform core (no OS dependencies)
  LlmEngine          llama.cpp wrapper: jinja chat templates, KV cache reuse, cancellation
  CorrectionService  sentence splitting, cache, prompts, filter for implausible model output
  TextDiff           word-level diff "original -> corrected" -> list of edits
  SuggestionSession  apply all / apply current / skip, offset tracking
  Prompts, LangDetect, SentenceSplitter, Config, ModelCatalog, HardwareProbe
src/platform/win/    Windows layer
  UiaService         UI Automation: focused field, caret, applying edits (dedicated MTA thread)
  Overlay            badge next to the line and the popup (GDI/GDI+, never take focus)
  Hotkeys, TrayIcon, WinUtil
src/app/             glue: App (UI thread), Worker (inference thread)
tools/grammatik-cli  CLI for testing models and prompts
```

The model returns the whole corrected text, and the edits are computed by a C++ diff. Small models are more reliable at rewriting text than at reporting exact error offsets.

Linux and macOS: the core is already cross-platform; what's missing is an implementation of `platform/` (AT-SPI or the Accessibility API).

## Limitations

- Works in apps that support UI Automation: Win32 fields, WinUI/UWP, Chromium/Electron (Chrome, Edge, Slack, Discord, VS Code), Office, Telegram Desktop. UIA support in Firefox is partial.
- If a field has no TextPattern, edits replace the whole value, and Ctrl+Z may not work.
- Texts longer than `maxTextLength` aren't checked automatically; you can select a part and rewrite it.
