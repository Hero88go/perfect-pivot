// Perfect Pivot: offline Spanish <-> English chat translation for Melee Unlocked.
// The game loads Mods/Plugins/PerfectPivot/perfect_pivot.dll when it is there and hands it chat lines; the
// translation runs here, on this DLL's own worker thread, with Mozilla's Bergamot engine (the one Firefox
// translates pages with) and its tiny Spanish/English models in models/esen and models/enes beside the DLL.
// Nothing leaves the PC.
// SPDX-License-Identifier: MPL-2.0
#include "perfect_pivot.h"

#include "translator/parser.h"
#include "translator/response.h"
#include "translator/response_options.h"
#include "translator/service.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace {
namespace mb = marian::bergamot;

std::wstring g_dir;
std::mutex g_mu;
std::condition_variable g_cv;
struct Job { std::string text; int to; PpDone done; void* ctx; };
std::deque<Job> g_jobs;
std::thread g_worker;
std::atomic<bool> g_stop{false};
PpLog g_log = nullptr;

void say(const std::string& s) { if (g_log) g_log(("perfect pivot: " + s).c_str()); }

std::string narrow(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, 0);
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

// The models' own settings, as Firefox runs these tiny models (one beam, int8 with the models' alphas).
std::string config_for(const std::string& dir) {
  std::ostringstream c;
  c << "models:\n  - " << dir << "/model.bin\n"
    << "vocabs:\n  - " << dir << "/vocab.spm\n  - " << dir << "/vocab.spm\n"
    << "shortlist:\n  - " << dir << "/lex.bin\n  - false\n"
    << "beam-size: 1\nnormalize: 1.0\nword-penalty: 0\nmax-length-break: 128\nmini-batch-words: 1024\n"
    << "workspace: 128\nmax-length-factor: 2.0\nskip-cost: true\ncpu-threads: 0\nquiet: true\n"
    << "quiet-translation: true\ngemm-precision: int8shiftAlphaAll\nalignment: soft\n";
  return c.str();
}

// Which language a chat line is in: Spanish words and letters against English ones. 1 English, 2 Spanish, 0 unsure.
int guess(const std::string& text) {
  static const char* es[] = {"el", "la", "los", "las", "que", "de", "y", "en", "un", "una", "es", "no", "por", "para",
                             "con", "como", "pero", "muy", "bien", "gracias", "hola", "buen", "buena", "juego", "jugar",
                             "eres", "estoy", "tu", "yo", "mi", "lo", "se", "del", "al", "si", "otra", "vez", "mas",
                             "ya", "porque", "quiero", "vamos", "amigo", "jaja", "nada", "todo", "aqui", "ahora"};
  static const char* en[] = {"the", "a", "an", "and", "is", "you", "i", "to", "of", "it", "that", "in", "for", "on",
                             "with", "my", "your", "good", "game", "thanks", "hello", "hi", "gg", "nice", "play",
                             "again", "are", "was", "this", "what", "lol", "one", "more", "me", "we", "can", "do",
                             "how", "just", "not", "yes", "no", "sorry", "wp", "well", "played", "lets", "go"};
  int s = 0, e = 0;
  for (unsigned char c : text) if (c >= 0xC3) ++s;   // n with tilde, accented vowels, inverted marks (UTF-8 lead bytes)
  s = std::min(s, 2) * 2;
  std::string word;
  auto flush = [&] {
    if (word.empty()) return;
    for (const char* w : es) if (word == w) { ++s; break; }
    for (const char* w : en) if (word == w) { ++e; break; }
    word.clear();
  };
  for (unsigned char c : text) {
    if (c < 0x80 && std::isalpha(c)) word += (char)std::tolower(c);
    else if (c < 0x80) flush();
    else word += (char)c;
  }
  flush();
  if (s > e) return 2;
  if (e > s) return 1;
  return 0;
}

std::unique_ptr<mb::BlockingService> g_service;
std::shared_ptr<mb::TranslationModel> g_models[3];   // [1]: to English (esen), [2]: to Spanish (enes)

std::shared_ptr<mb::TranslationModel> model_to(int to) {
  if (g_models[to]) return g_models[to];
  const std::string dir = narrow(g_dir) + (to == 1 ? "/models/esen" : "/models/enes");
  if (GetFileAttributesA((dir + "/model.bin").c_str()) == INVALID_FILE_ATTRIBUTES) { say("no model in " + dir); return nullptr; }
  const auto t0 = GetTickCount64();
  auto options = mb::parseOptionsFromString(config_for(dir), /*validate=*/false);
  g_models[to] = std::make_shared<mb::TranslationModel>(options);
  say(std::string("model ") + (to == 1 ? "es-en" : "en-es") + " loaded in " + std::to_string(GetTickCount64() - t0) + " ms");
  return g_models[to];
}

void work() {
  try {
    mb::BlockingService::Config config;
    config.cacheSize = 0;
    g_service = std::make_unique<mb::BlockingService>(config);
  } catch (const std::exception& e) { say(std::string("engine did not start: ") + e.what()); }
  for (;;) {
    Job job;
    {
      std::unique_lock<std::mutex> lk(g_mu);
      g_cv.wait(lk, [] { return g_stop.load() || !g_jobs.empty(); });
      if (g_stop.load()) return;
      job = std::move(g_jobs.front());
      g_jobs.pop_front();
    }
    std::string out;
    bool translated = false;
    try {
      const int from = guess(job.text);
      if (g_service && from != 0 && from != job.to) {
        if (auto m = model_to(job.to)) {
          const auto t0 = GetTickCount64();
          mb::ResponseOptions ro;
          std::vector<std::string> in{job.text};
          std::vector<mb::ResponseOptions> ros{ro};
          auto r = g_service->translateMultiple(m, std::move(in), ros);
          if (!r.empty()) {
            out = r.front().target.text;
            translated = !out.empty() && out != job.text;
            say("\"" + job.text + "\" -> \"" + out + "\" (" + std::to_string(GetTickCount64() - t0) + " ms)");
          }
        }
      }
    } catch (const std::exception& e) { say(std::string("translation failed: ") + e.what()); }
    if (job.done) job.done(job.ctx, translated ? out.c_str() : nullptr);
  }
}
}  // namespace

extern "C" {
__declspec(dllexport) uint32_t pp_api_version = PP_API;

__declspec(dllexport) int pp_init(const wchar_t* plugin_dir, PpLog log) {
  g_log = log;
  if (g_worker.joinable()) return 1;
  g_dir = plugin_dir ? plugin_dir : L".";
  g_stop = false;
  g_worker = std::thread(work);
  say("ready (offline Spanish <-> English)");
  return 1;
}

__declspec(dllexport) void pp_translate(const char* text, int to, PpDone done, void* ctx) {
  if (!text || (to != PP_ENGLISH && to != PP_SPANISH)) { if (done) done(ctx, nullptr); return; }
  { std::lock_guard<std::mutex> lk(g_mu); g_jobs.push_back({text, to, done, ctx}); }
  g_cv.notify_one();
}

__declspec(dllexport) int pp_guess(const char* text) { return text ? guess(text) : 0; }

__declspec(dllexport) void pp_shutdown(void) {
  { std::lock_guard<std::mutex> lk(g_mu); g_stop = true; g_jobs.clear(); }
  g_cv.notify_all();
  if (g_worker.joinable()) g_worker.join();
  for (auto& m : g_models) m.reset();
  g_service.reset();
}
}
