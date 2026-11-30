// Perfect Pivot's C interface (the game loads it by name; plain C across the boundary).
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <stdint.h>
#define PP_API 1
enum { PP_ENGLISH = 1, PP_SPANISH = 2 };
#ifdef __cplusplus
extern "C" {
#endif
// Called on the plugin's worker thread: the translation, or null when the line stays as it is (already in that
// language, unsure, or no model).
typedef void (*PpDone)(void* ctx, const char* translated);
typedef void (*PpLog)(const char* line);
// exported: uint32_t pp_api_version (PP_API)
typedef int (*PpInitFn)(const wchar_t* plugin_dir, PpLog log);
typedef void (*PpTranslateFn)(const char* text, int to, PpDone done, void* ctx);
typedef int (*PpGuessFn)(const char* text);   // 1 English, 2 Spanish, 0 unsure
typedef void (*PpShutdownFn)(void);
#ifdef __cplusplus
}
#endif
