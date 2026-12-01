#include "recomp.h"
#include "imports.h"
#include "test.h"

void mss32_register(void);

const char *g_game_dir = ".", *g_cd_dir = ".";

static CPU c;

static uint32_t call1(const char *name, uint32_t a0)
{
    c.ESP = 0x001ffff0;
    WMEM32(c.ESP + 4, a0);
    const ImportDef *imp = import_find("mss32.dll", name);
    CHECK(imp != NULL);
    return imp->fn(&c);
}

static uint32_t call3(const char *name, uint32_t a0, uint32_t a1, uint32_t a2)
{
    c.ESP = 0x001ffff0;
    WMEM32(c.ESP + 4, a0);
    WMEM32(c.ESP + 8, a1);
    WMEM32(c.ESP + 12, a2);
    const ImportDef *imp = import_find("mss32.dll", name);
    CHECK(imp != NULL);
    return imp->fn(&c);
}

static uint32_t call0(const char *name)
{
    c.ESP = 0x001ffff0;
    const ImportDef *imp = import_find("mss32.dll", name);
    CHECK(imp != NULL);
    return imp->fn(&c);
}

int main(void)
{
    CHECK(mem_init() == 0);
    mss32_register();
    CHECK_EQ(call0("_AIL_startup@0"), 1u);

    uint32_t h = call0("_AIL_allocate_sample_handle@4");
    CHECK(h != 0);
    call1("_AIL_init_sample@4", h);
    CHECK_EQ(call1("_AIL_sample_status@4", h), 2u);

    uint32_t data = 0x10000000u;
    for (int i = 0; i < 32; i++)
        WMEM16(data + (uint32_t)i * 2u, (uint16_t)(i * 100));
    call3("_AIL_set_sample_address@12", h, data, 64u);
    call1("_AIL_start_sample@4", h);
    CHECK_EQ(call1("_AIL_sample_status@4", h), 4u);

    CHECK_EQ(call1("_AIL_stream_status@4", 0x00010500u), 2u);
    CHECK_EQ(call1("_AIL_redbook_status@4", 0u), 3u);
    TEST_MAIN_END;
}