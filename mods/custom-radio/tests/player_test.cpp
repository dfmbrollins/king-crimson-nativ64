// The player alone: every format decodes, a broken file is skipped, next/previous work.
#include "player.hpp"
#include <windows.h>
#include <cstdarg>
#include <map>
static std::mutex mu;
static std::map<unsigned, long long> frames_by_rate;
static int flushes;
static void push(const int16_t*, size_t frames, unsigned rate, float) { std::lock_guard<std::mutex> lk(mu); frames_by_rate[rate] += frames; }
static void flush() { ++flushes; }
static long long depth() { return 0; }
static long long hand() { return -1; }
static void logf(const char* f, ...) { va_list ap; va_start(ap, f); vprintf(f, ap); va_end(ap); puts(""); }
int main(int, char** argv)
{
    fm::Player p;
    fm::AudioApi api{};
    api.feed_push = push; api.feed_flush = flush; api.feed_depth = depth; api.feed_hand_depth = hand;
    p.start(&logf, &api, "test", argv[1], false, 1.0f);
    p.set_active(true);
    Sleep(1500);            // 4 songs of 3 s decode in well under this; the list wraps around
    const unsigned seq = p.title_seq();
    p.next(); Sleep(100); p.previous(); Sleep(100);
    p.stop();
    long long total = 0;
    for (auto& [r, n] : frames_by_rate) { printf("rate %u: %lld frames\n", r, n); total += n; }
    const bool ok = p.songs() == 5 && seq >= 4 && total > 44100 * 12 && flushes == 2;
    puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
