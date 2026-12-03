#include "test.h"
#include "core/Utf.h"

#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

std::string gktest::show(const std::u16string& s) { return gk::toUtf8(s); }

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;
    for (auto& c : gktest::registry()) {
        if (filter && !std::strstr(c.name, filter)) continue;
        int before = gktest::failures();
        c.fn();
        ++run;
        std::printf("[%s] %s\n", gktest::failures() == before ? " OK " : "FAIL", c.name);
    }
    std::printf("\n%d tests, %d failed checks\n", run, gktest::failures());
    return gktest::failures() ? 1 : 0;
}
