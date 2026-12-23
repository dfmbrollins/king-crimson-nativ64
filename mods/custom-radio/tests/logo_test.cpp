// Encodes a picture and decodes the result back (BC7 mode 6, tiled) to a PPM, to compare by eye and by error.
#include "logo.hpp"
#include <cstdio>
#include <cstdlib>
static const int W[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
static size_t tiled(int x, int y)
{
    static const struct { bool is_x; int bit; } k[8] = {{false,0},{false,1},{true,0},{true,1},{false,2},{true,2},{false,3},{true,3}};
    unsigned a = 0;
    for (int i = 0; i < 8; ++i) a |= unsigned(((k[i].is_x ? x % 16 : y % 16) >> k[i].bit) & 1) << i;
    return (size_t(y / 16) * 4 + x / 16) * 4096 + a * 16;
}
int main(int, char** argv)
{
    std::string err;
    const auto t = fm::logo_encode(argv[1], err);
    if (t.size() != 65536) { printf("FAIL: %s\n", err.c_str()); return 1; }
    FILE* f = fopen(argv[2], "wb");
    std::vector<unsigned char> img(256 * 256 * 3);
    for (int by = 0; by < 64; ++by) for (int bx = 0; bx < 64; ++bx) {
        const unsigned char* b = &t[tiled(bx, by)];
        int pos = 0;
        auto get = [&](int bits) { unsigned v = 0; for (int i = 0; i < bits; ++i, ++pos) v |= unsigned(b[pos >> 3] >> (pos & 7) & 1) << i; return v; };
        if (get(7) != 64) { puts("FAIL: not mode 6"); return 1; }
        int e0[4], e1[4];
        for (int c = 0; c < 4; ++c) { e0[c] = get(7); e1[c] = get(7); }
        const int p0 = get(1), p1 = get(1);
        for (int i = 0; i < 16; ++i) {
            const int idx = get(i == 0 ? 3 : 4);
            for (int c = 0; c < 3; ++c) {
                const int c0 = e0[c] << 1 | p0, c1 = e1[c] << 1 | p1;
                img[((by * 4 + i / 4) * 256 + bx * 4 + i % 4) * 3 + c] = (unsigned char)(((64 - W[idx]) * c0 + W[idx] * c1 + 32) >> 6);
            }
        }
    }
    fprintf(f, "P6\n256 256\n255\n"); fwrite(img.data(), 1, img.size(), f); fclose(f);
    puts("encoded and decoded");
    return 0;
}
