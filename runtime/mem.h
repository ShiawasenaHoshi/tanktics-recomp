#pragma once
#include <stdint.h>
#include <string.h>

extern uint8_t *mem_base;

int mem_init(void);
void mem_read_block(uint32_t a, void *dst, uint32_t n);
void mem_write_block(uint32_t a, const void *src, uint32_t n);
void mem_fill(uint32_t a, uint8_t v, uint32_t n);
uint32_t mem_strlen(uint32_t a);
uint32_t mem_host_to_guest(const void *p);
uint32_t hostobj_alloc(uint32_t size);
void hostobj_free(uint32_t a, uint32_t size);
uint32_t hostobj_strdup(const char *s);
int mem_range_valid(uint32_t a, uint32_t n);
int mem_open_guest_range(uint32_t start, uint32_t end);

#define G2H(a) (mem_base + (uint32_t)(a))

#if defined(GUEST_HOST_BIG_ENDIAN_TEST) || (defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
/* Шов для big-endian хостов (Wii): гостевой порядок собирается побайтово. */
static inline uint8_t  MEM8(uint32_t a) { return G2H(a)[0]; }
static inline uint16_t MEM16(uint32_t a) { const uint8_t *p = G2H(a); return (uint16_t)(p[0] | p[1] << 8); }
static inline uint32_t MEM32(uint32_t a) { const uint8_t *p = G2H(a); return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint64_t MEM64(uint32_t a) { return (uint64_t)MEM32(a) | (uint64_t)MEM32(a + 4) << 32; }
static inline void WMEM8(uint32_t a, uint8_t v) { G2H(a)[0] = v; }
static inline void WMEM16(uint32_t a, uint16_t v) { uint8_t *p = G2H(a); p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void WMEM32(uint32_t a, uint32_t v) { uint8_t *p = G2H(a); p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static inline void WMEM64(uint32_t a, uint64_t v) { WMEM32(a, (uint32_t)v); WMEM32(a + 4, (uint32_t)(v >> 32)); }
#else
static inline uint8_t  MEM8(uint32_t a) { return G2H(a)[0]; }
static inline uint16_t MEM16(uint32_t a) { uint16_t v; memcpy(&v, G2H(a), 2); return v; }
static inline uint32_t MEM32(uint32_t a) { uint32_t v; memcpy(&v, G2H(a), 4); return v; }
static inline uint64_t MEM64(uint32_t a) { uint64_t v; memcpy(&v, G2H(a), 8); return v; }
static inline void WMEM8(uint32_t a, uint8_t v) { G2H(a)[0] = v; }
static inline void WMEM16(uint32_t a, uint16_t v) { memcpy(G2H(a), &v, 2); }
static inline void WMEM32(uint32_t a, uint32_t v) { memcpy(G2H(a), &v, 4); }
static inline void WMEM64(uint32_t a, uint64_t v) { memcpy(G2H(a), &v, 8); }
#endif