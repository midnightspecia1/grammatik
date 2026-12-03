<p align="center">
  <img src="assets/logo.png" width="128" alt="Grammatik logo">
</p>

<h1 align="center">Grammatik</h1>

<p align="center">Локальный помощник по грамматике и стилю в духе Grammarly. Работает в любом приложении, полностью офлайн, на C++ и llama.cpp.</p>

---

## Как это работает

1. Вы печатаете в любом текстовом поле: мессенджер, браузер, почта, Блокнот.
2. Рядом со строкой появляется значок <img src="assets/logo-64.png" width="16">:
   - янтарная точка — идёт проверка;
   - красный кружок с числом — сколько найдено правок;
   - зелёная точка — ошибок нет.
3. Хоткей или клик по значку показывает список правок; дальше хоткеями применяете или пропускаете их.

| Действие | Хоткей по умолчанию |
|---|---|
| Показать/скрыть правки | `Ctrl+Alt+G` (или клик по значку) |
| Применить **все** правки | `Ctrl+Alt+Enter` |
| Применить текущую и перейти к следующей | `Ctrl+Alt+→` |
| Пропустить текущую | `Ctrl+Alt+↓` |
| Переформулировать выделенное (или всё поле); повторное нажатие — следующий стиль | `Ctrl+Alt+R` |
| Закрыть попап | `Esc` |

Хоткеи применения и пропуска регистрируются только когда есть что применять, поэтому в остальное время они не перехватывают сочетания у других программ.

Правки вводятся через выделение и печать, а не подменой всего текста, поэтому **Ctrl+Z в приложении их откатывает**. Стили переформулировки: Formal, Casual, Friendly, Concise, Business, Clear.

Языки: английский и польский. Язык определяется автоматически, модель никогда не переводит текст.

## Модели

Нужна одна GGUF-модель в папке `models/`. Скачать её можно из меню в трее: **Model → Download**.

| Модель | Размер | Для чего |
|---|---|---|
| **Gemma 4 E4B** (по умолчанию) | 5.0 ГБ | Лучший баланс: ~0.7 с на предложение даже на CPU, хорошо и EN, и PL |
| Qwen3.5 4B | 2.7 ГБ | Точнее всех на EN, но в ~3 раза медленнее |
| Gemma 4 E2B | 3.1 ГБ | Слабые ноутбуки |
| Bielik 4.5B v3 | 5.0 ГБ | Специализирована на польском |
| Bielik 11B v3.2 | 6.7 ГБ | Лучшее качество PL, нужна GPU 8+ ГБ |
| Qwen3.5 9B | 5.7 ГБ | Лучшие переформулировки, GPU 8+ ГБ |
| Gemma 4 12B | 7.1 ГБ | Максимальное качество, GPU 10+ ГБ |

Замеры на CPU (20 потоков, без GPU) по корпусу из `tests/corpus`:

| Модель | EN точно | PL точно | Время на предложение |
|---|---|---|---|
| Gemma 4 E4B | 13/15 | 11/13 | ~0.7–1.1 с |
| Qwen3.5 4B | 15/15 | 11/13 | ~2.4–3.3 с |

### Как приложение бережёт ресурсы

- Модель загружается при первой проверке и выгружается после 10 минут простоя (`idleUnloadMinutes`).
- Инференс идёт в потоке с пониженным приоритетом, используется половина ядер.
- Текст проверяется по предложениям с кэшем: пока вы печатаете, в модель уходит только редактируемое предложение.
- Проверка запускается через 700 мс после паузы в наборе; устаревшие запросы отменяются.
- Общий системный промпт лежит в KV-кэше и не пересчитывается.
- В простое процесс не нагружает CPU: опрос UI Automation раз в 200 мс.

## Сборка

Требования: Windows 10/11, Visual Studio 2022, CMake ≥ 3.21.

```powershell
git clone --recursive <repo> grammatik
cd grammatik
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
.\build\Release\grammatik.exe
```

GPU-ускорение:

- Vulkan: `-DGRAMMATIK_VULKAN=ON`, нужен Vulkan SDK 1.4+ с SPIRV-Headers.
- CUDA: `-DGRAMMATIK_CUDA=ON`, нужен CUDA Toolkit.

Без GPU всё работает на CPU.

### Проверка без UI

```powershell
.\build\Release\grammatik-tests.exe                                        # unit-тесты
.\build\Release\grammatik-cli.exe --hw                                     # железо и рекомендуемая модель
.\build\Release\grammatik-cli.exe --models                                 # каталог моделей
echo "i has went home" | .\build\Release\grammatik-cli.exe -m models\gemma-4-E4B-it-Q4_K_M.gguf
echo "hey send me the file asap" | .\build\Release\grammatik-cli.exe -m models\gemma-4-E4B-it-Q4_K_M.gguf --rewrite formal
.\build\Release\grammatik-cli.exe -m models\gemma-4-E4B-it-Q4_K_M.gguf --corpus tests\corpus\pl.tsv
```

## Настройки

Файл `%APPDATA%\Grammatik\config.json` открывается из трея: **Settings**, затем **Reload settings**.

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

Поля паролей пропускаются всегда.

## Архитектура

```
src/core/            кроссплатформенное ядро (без зависимостей от ОС)
  LlmEngine          обёртка llama.cpp: jinja-шаблоны чата, переиспользование KV-кэша, отмена
  CorrectionService  разбивка на предложения, кэш, промпты, фильтр «неправдоподобных» ответов
  TextDiff           пословный diff «оригинал → исправление» → список правок
  SuggestionSession  применить все / текущую / пропустить, пересчёт смещений
  Prompts, LangDetect, SentenceSplitter, Config, ModelCatalog, HardwareProbe
src/platform/win/    Windows-слой
  UiaService         UI Automation: поле в фокусе, каретка, применение правок (отдельный MTA-поток)
  Overlay            значок у строки и попап (GDI/GDI+, никогда не забирают фокус)
  Hotkeys, TrayIcon, WinUtil
src/app/             склейка: App (UI-поток), Worker (поток инференса)
tools/grammatik-cli  CLI для проверки моделей и промптов
```

Модель возвращает исправленный текст целиком, а правки вычисляет diff на C++. Малые модели надёжнее переписывают текст, чем называют точные смещения ошибок.

Linux и macOS: ядро уже кроссплатформенное, нужно реализовать `platform/` (AT-SPI или Accessibility API).

## Ограничения

- Работает в приложениях, которые поддерживают UI Automation: Win32-поля, WinUI/UWP, Chromium/Electron (Chrome, Edge, Slack, Discord, VS Code), Office, Telegram Desktop. В Firefox поддержка UIA частичная.
- Если у поля нет TextPattern, правки применяются заменой всего значения, и Ctrl+Z может не сработать.
- Тексты длиннее `maxTextLength` автоматически не проверяются; их можно выделить и переформулировать.
