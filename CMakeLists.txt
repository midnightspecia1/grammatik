cmake_minimum_required(VERSION 3.21)
project(grammatik VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(GRAMMATIK_BUILD_APP   "Build the desktop app (Windows only for now)" ${WIN32})
option(GRAMMATIK_BUILD_CLI   "Build grammatik-cli"                          ON)
option(GRAMMATIK_BUILD_TESTS "Build unit tests"                             ON)
option(GRAMMATIK_VULKAN      "Enable Vulkan GPU backend in llama.cpp"       OFF)
option(GRAMMATIK_CUDA        "Enable CUDA GPU backend in llama.cpp"         OFF)
option(GRAMMATIK_PORTABLE    "Build for any x64 CPU (used by the installer)" OFF)

# ---- llama.cpp (library only) ----
if (GRAMMATIK_PORTABLE)
    # llama.cpp as DLLs, with one CPU backend per instruction set (SSE4.2 ... AVX-512).
    # The best one for the machine is picked at startup.
    set(BUILD_SHARED_LIBS     ON  CACHE BOOL "" FORCE)
    set(GGML_BACKEND_DL       ON  CACHE BOOL "" FORCE)
    set(GGML_CPU_ALL_VARIANTS ON  CACHE BOOL "" FORCE)
    set(GGML_NATIVE           OFF CACHE BOOL "" FORCE)
    # keep the DLLs and the exe in one folder
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
else()
    set(BUILD_SHARED_LIBS     OFF CACHE BOOL "" FORCE)
    set(GGML_NATIVE           ON  CACHE BOOL "")
endif()
set(LLAMA_BUILD_COMMON    ON  CACHE BOOL "" FORCE)   # jinja chat templates
set(LLAMA_BUILD_TESTS     OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TOOLS     OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_EXAMPLES  OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_SERVER    OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_APP       OFF CACHE BOOL "" FORCE)
set(LLAMA_OPENSSL         OFF CACHE BOOL "" FORCE)
set(LLAMA_ALL_WARNINGS    OFF CACHE BOOL "" FORCE)
set(GGML_VULKAN ${GRAMMATIK_VULKAN} CACHE BOOL "" FORCE)
set(GGML_CUDA   ${GRAMMATIK_CUDA}   CACHE BOOL "" FORCE)
add_subdirectory(third_party/llama.cpp EXCLUDE_FROM_ALL)

# our code is C++20 (llama.cpp itself stays on C++17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (MSVC)
    add_compile_options(/utf-8 /W3 /permissive-)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

# ---- core (cross-platform) ----
add_library(grammatik_core STATIC
    src/core/Utf.cpp
    src/core/TextDiff.cpp
    src/core/SentenceSplitter.cpp
    src/core/LangDetect.cpp
    src/core/SuggestionSession.cpp
    src/core/LlmEngine.cpp
    src/core/Prompts.cpp
    src/core/CorrectionService.cpp
    src/core/Config.cpp
    src/core/HardwareProbe.cpp
    src/core/ModelCatalog.cpp
)
target_include_directories(grammatik_core PUBLIC src
    PRIVATE third_party/llama.cpp/vendor)
target_link_libraries(grammatik_core PUBLIC llama ggml PRIVATE llama-common)

# ---- CLI ----
if (GRAMMATIK_BUILD_CLI)
    add_executable(grammatik-cli tools/grammatik-cli.cpp)
    target_link_libraries(grammatik-cli PRIVATE grammatik_core)
endif()

# ---- tests ----
if (GRAMMATIK_BUILD_TESTS)
    enable_testing()
    add_executable(grammatik-tests tests/test_main.cpp tests/test_diff.cpp tests/test_session.cpp tests/test_text.cpp)
    target_link_libraries(grammatik-tests PRIVATE grammatik_core)
    add_test(NAME grammatik-tests COMMAND grammatik-tests)
endif()

# ---- desktop app ----
if (GRAMMATIK_BUILD_APP AND WIN32)
    add_executable(grammatik WIN32
        src/app/main.cpp
        src/app/App.cpp
        src/app/Worker.cpp
        src/platform/win/UiaService.cpp
        src/platform/win/ClickWatcher.cpp
        src/platform/win/Hotkeys.cpp
        src/platform/win/Overlay.cpp
        src/platform/win/TrayIcon.cpp
        src/platform/win/WinUtil.cpp
        src/app/grammatik.manifest
        src/app/grammatik.rc
    )
    target_link_libraries(grammatik PRIVATE grammatik_core uiautomationcore ole32 oleaut32 user32 gdi32 shell32 comctl32 shlwapi)
endif()
