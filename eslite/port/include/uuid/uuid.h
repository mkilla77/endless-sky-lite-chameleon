// ES-lite port: the libuuid calls EsUuid uses, with a deterministic generator.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char uuid_t[16];

#ifdef __cplusplus
extern "C" {
#endif
static inline void uuid_generate_random(uuid_t out)
{
	static uint64_t state = 0x9E3779B97F4A7C15ull;
	for(int i = 0; i < 16; ++i)
	{
		state = state * 6364136223846793005ull + 1442695040888963407ull;
		out[i] = (unsigned char)(state >> 56);
	}
	out[6] = (out[6] & 0x0F) | 0x40;
	out[8] = (out[8] & 0x3F) | 0x80;
}
static inline void uuid_copy(uuid_t dst, const uuid_t src) { memcpy(dst, src, 16); }
static inline void uuid_clear(uuid_t u) { memset(u, 0, 16); }
static inline int uuid_is_null(const uuid_t u) { for(int i = 0; i < 16; ++i) if(u[i]) return 0; return 1; }
static inline int uuid_compare(const uuid_t a, const uuid_t b) { return memcmp(a, b, 16); }
static inline void uuid_unparse_lower(const uuid_t u, char *out)
{
	sprintf(out, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
		u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
}
static inline void uuid_unparse(const uuid_t u, char *out) { uuid_unparse_lower(u, out); }
static inline int uuid_parse(const char *in, uuid_t u)
{
	if(strlen(in) != 36)
		return -1;
	for(int i = 0, j = 0; i < 16; ++i)
	{
		if(in[j] == '-')
			++j;
		unsigned v;
		if(sscanf(in + j, "%2x", &v) != 1)
			return -1;
		u[i] = (unsigned char)v;
		j += 2;
	}
	return 0;
}
#ifdef __cplusplus
}
#endif
