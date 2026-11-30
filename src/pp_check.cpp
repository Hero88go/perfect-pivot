// pp_check <plugin dir>: loads perfect_pivot.dll from that folder as the game does and translates a few chat lines
// both ways. Exit 0 when every line came back translated and the English lines were left alone for English.
#include "perfect_pivot.h"
#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>
#include <mutex>
#include <condition_variable>

static std::mutex mu; static std::condition_variable cv; static int left_ = 0; static std::vector<std::string> outs;
static void on_log(const char* l) { std::printf("%s\n", l); }
static void on_done(void* ctx, const char* t) {
  std::lock_guard<std::mutex> lk(mu); outs[(size_t)(intptr_t)ctx] = t ? t : "(unchanged)"; --left_; cv.notify_all();
}
int wmain(int argc, wchar_t** argv) {
  const std::wstring dir = argc > 1 ? argv[1] : L".";
  HMODULE m = LoadLibraryExW((dir + L"\\perfect_pivot.dll").c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!m) { std::printf("no dll (%lu)\n", GetLastError()); return 2; }
  auto init = (PpInitFn)(void*)GetProcAddress(m, "pp_init");
  auto tr = (PpTranslateFn)(void*)GetProcAddress(m, "pp_translate");
  auto down = (PpShutdownFn)(void*)GetProcAddress(m, "pp_shutdown");
  if (!init || !tr || !down) return 3;
  init(dir.c_str(), on_log);
  struct Case { const char* text; int to; bool want; };
  const Case cases[] = {
    {"hola, buen juego amigo", PP_ENGLISH, true},
    {"otra vez? quiero jugar con Fox", PP_ENGLISH, true},
    {"gracias por jugar, eres muy bueno", PP_ENGLISH, true},
    {"good game, thanks for playing", PP_SPANISH, true},
    {"do you want to play again?", PP_SPANISH, true},
    {"good game, thanks for playing", PP_ENGLISH, false},   // already English: left alone
  };
  const int n = sizeof cases / sizeof cases[0];
  outs.assign(n, ""); left_ = n;
  const DWORD t0 = GetTickCount();
  for (int i = 0; i < n; ++i) tr(cases[i].text, cases[i].to, on_done, (void*)(intptr_t)i);
  { std::unique_lock<std::mutex> lk(mu); cv.wait_for(lk, std::chrono::seconds(60), [] { return left_ == 0; }); }
  int bad = 0;
  for (int i = 0; i < n; ++i) {
    const bool changed = outs[i] != "(unchanged)" && !outs[i].empty();
    std::printf("%s | %s -> %s\n", changed == cases[i].want ? "ok  " : "FAIL", cases[i].text, outs[i].c_str());
    if (changed != cases[i].want) ++bad;
  }
  std::printf("%d lines in %lu ms, %d wrong\n", n, GetTickCount() - t0, bad);
  down();
  return bad ? 1 : 0;
}
