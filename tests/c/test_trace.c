#include "trace.h"
#include "platform.h"
#include "test.h"

void plat_test_advance_frame(void);

int main(void) {
    g_trace_imports = 1;
    trace_imports_set_skip_list("USER32.dll!GetKeyState,KERNEL32.dll!GetTickCount");
    CHECK(trace_imports_skip("KERNEL32.dll!GetTickCount"));
    CHECK(trace_imports_skip("user32.dll!getkeystate"));
    CHECK(!trace_imports_skip("USER32.dll!PeekMessageA"));
    trace_imports_set_from_frame(10);
    CHECK(!trace_imports_active());
    plat_test_advance_frame();
    for (int i = 0; i < 10; i++) plat_test_advance_frame();
    CHECK(trace_imports_active());
    g_trace_imports = 0;
    CHECK(!trace_imports_active());
    TEST_MAIN_END;
}