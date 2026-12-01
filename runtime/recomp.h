#pragma once
/* Единственный заголовок, который включает сгенерированный код. */
#include <math.h>
#include <stdint.h>
#include "cpu_regs.h"
#include "mem.h"
#include "x87.h"
#include "userops.h"
#if __has_include("dispatch.h")
#include "dispatch.h"
#include "diag.h"
#endif
#ifndef RET_CHECK
#define RET_CHECK(c, got, expected) ((void)(c), (void)(got), (void)(expected))
#endif