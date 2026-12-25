// osk-etc2: rewrites the DXT textures inside converted OpenSK paks (*.osk) as ETC2 / EAC, which Mali GPUs can sample. In place:
// every 4 x 4 block keeps its size and its position, so nothing else in the pak changes.
//
//   osk-etc2 [--jobs N] [--verify] DATA_FOLDER
//
//   UBC1 -> ETC2 RGB8 with 1-bit alpha   UBC2, UBC3 -> ETC2 RGBA8   UBC4 -> EAC R11   UBC5 -> EAC RG11
//
// Cube maps stay as they are. A pak that has been rewritten is marked in its header (reserved[4]), so the tool can be run again.
// When all are done, etc2.txt in the folder tells the renderer. Encoder: etcpak (BSD-3-Clause), plus the blocks it has none for:
// one-bit alpha leaves no room for ETC's "individual" blocks, and blocks with holes have a coding of their own.
#include <fcntl.h>
#include <osk/pak.h>
#include <osk/textail.h>
#include <osk/texture.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Decode.hpp"
#include "ProcessRGB.hpp"
#include "bc_codec.h"

namespace {
constexpr u32 DONE = 0x32435445u; // "ETC2"
bool g_verify;
std::mutex g_lock;
double g_error[6];
u64 g_texels[6];

struct Px { u8 r, g, b, a; };

int dist2(const int *a, const Px &p) { const int r = a[0] - p.r, g = a[1] - p.g, b = a[2] - p.b; return 3 * r * r + 6 * g * g + b * b; }
int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

const int k_mod[8][2] = {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}};
const int k_dist[8] = {3, 6, 11, 16, 23, 32, 41, 64};

// Which of the four paints each texel takes; index 2 is the hole when there is one. Returns the error.
int choose(const int paint[4][3], const Px *px, const u8 *which, int n, bool holes, u8 *sel) {
    int e = 0;
    for (int i = 0; i < n; i++) {
        const Px &p = px[which[i]];
        if (holes && !p.a) { sel[which[i]] = 2; continue; }
        int best = 1 << 30, at = 0;
        for (int k = 0; k < 4; k++) {
            if (holes && k == 2) continue;
            const int d = dist2(paint[k], p);
            if (d < best) best = d, at = k;
        }
        sel[which[i]] = (u8)at, e += best;
    }
    return e;
}

u64 planes(const u8 *sel) { // texel y * 4 + x -> bit x * 4 + y of both planes
    u64 v = 0;
    for (int x = 0; x < 4; x++)
        for (int y = 0; y < 4; y++) {
            const u64 s = sel[y * 4 + x];
            v |= (s & 1u) << (x * 4 + y) | (s >> 1) << (x * 4 + y + 16);
        }
    return v;
}

// A block of the format with one-bit alpha, any texels. px in rows.
u64 encode_a1(const Px *px) {
    bool holes = false, any = false;
    for (int i = 0; i < 16; i++) px[i].a ? any = true : holes = true;
    const u64 opaque = holes ? 0 : 1ull << 33;
    int best = 1 << 30;
    u64 out = 0;
    u8 sel[16];
    static const u8 all[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    if (!any) {
        std::memset(sel, 2, 16);
        return planes(sel);
    }
    // two halves, their mean colours close together
    for (int flip = 0; flip < 2; flip++) {
        u8 half[2][8];
        int nh[2] = {0, 0}, c5[2][3];
        for (int i = 0; i < 16; i++) { const int h = flip ? i >= 8 : (i & 3) >= 2; half[h][nh[h]++] = (u8)i; }
        for (int h = 0; h < 2; h++) {
            int s[3] = {0, 0, 0}, n = 0;
            for (int i = 0; i < 8; i++) { const Px &p = px[half[h][i]]; if (p.a) s[0] += p.r, s[1] += p.g, s[2] += p.b, n++; }
            for (int k = 0; k < 3; k++) c5[h][k] = n ? (s[k] * 31 + n * 255 / 2) / (n * 255) : -1;
        }
        for (int k = 0; k < 3; k++) {
            if (c5[0][k] < 0) c5[0][k] = c5[1][k];
            if (c5[1][k] < 0) c5[1][k] = c5[0][k];
        }
        for (int k = 0; k < 3; k++) { // -4..3 apart
            while (c5[1][k] - c5[0][k] > 3) { c5[1][k]--; if (c5[1][k] - c5[0][k] > 3) c5[0][k]++; }
            while (c5[1][k] - c5[0][k] < -4) { c5[1][k]++; if (c5[1][k] - c5[0][k] < -4) c5[0][k]--; }
        }
        int e = 0;
        u64 v = opaque | (u64)flip << 32;
        for (int h = 0; h < 2; h++) {
            int eb = 1 << 30, tb = 0;
            u8 sb[16];
            for (int t = 0; t < 8; t++) {
                const int m[4] = {holes ? 0 : k_mod[t][0], k_mod[t][1], -k_mod[t][0], -k_mod[t][1]};
                int paint[4][3];
                for (int i = 0; i < 4; i++)
                    for (int k = 0; k < 3; k++) paint[i][k] = clamp255((c5[h][k] << 3 | c5[h][k] >> 2) + m[i]);
                u8 s[16];
                const int d = choose(paint, px, half[h], 8, holes, s);
                if (d < eb) { eb = d, tb = t; for (int i = 0; i < 8; i++) sb[half[h][i]] = s[half[h][i]]; }
            }
            e += eb;
            v |= (u64)tb << (h ? 34 : 37);
            for (int i = 0; i < 8; i++) sel[half[h][i]] = sb[half[h][i]];
        }
        for (int k = 0; k < 3; k++) v |= (u64)c5[0][k] << (59 - 8 * k) | (u64)((c5[1][k] - c5[0][k]) & 7) << (56 - 8 * k);
        if (e < best) best = e, out = v | planes(sel);
    }
    if (best == 0) return out;
    // two colours with a distance around one (T) or both (H) of them
    int lo = -1, hi = -1, far = -1;
    for (int i = 0; i < 16; i++) // the two texels that are furthest apart
        for (int j = i + 1; j < 16; j++) {
            if (!px[i].a || !px[j].a) continue;
            const int c[3] = {px[i].r, px[i].g, px[i].b}, d = dist2(c, px[j]);
            if (d > far) far = d, lo = i, hi = j;
        }
    if (lo < 0) return out;
    float m[2][3] = {{(float)px[lo].r, (float)px[lo].g, (float)px[lo].b}, {(float)px[hi].r, (float)px[hi].g, (float)px[hi].b}};
    for (int it = 0; it < 4; it++) {
        float s[2][3] = {}, n[2] = {0, 0};
        for (int i = 0; i < 16; i++) {
            if (!px[i].a) continue;
            float d[2];
            for (int k = 0; k < 2; k++) d[k] = 3 * std::pow(m[k][0] - px[i].r, 2.f) + 6 * std::pow(m[k][1] - px[i].g, 2.f) + std::pow(m[k][2] - px[i].b, 2.f);
            const int k = d[1] < d[0];
            s[k][0] += px[i].r, s[k][1] += px[i].g, s[k][2] += px[i].b, n[k]++;
        }
        for (int k = 0; k < 2; k++)
            if (n[k] > 0) for (int c = 0; c < 3; c++) m[k][c] = s[k][c] / n[k];
    }
    int q[2][3];
    for (int k = 0; k < 2; k++)
        for (int c = 0; c < 3; c++) q[k][c] = std::min(15, (int)(m[k][c] * 15.f / 255.f + 0.5f));
    for (int order = 0; order < 2; order++) {
        const int *a = q[order], *b = q[!order];
        const int na = a[0] << 8 | a[1] << 4 | a[2], nb = b[0] << 8 | b[1] << 4 | b[2];
        for (int d = 0; d < 8; d++) {
            int paint[4][3];
            for (int c = 0; c < 3; c++) {
                const int A = a[c] * 17, B = b[c] * 17;
                paint[0][c] = A, paint[1][c] = clamp255(B + k_dist[d]), paint[2][c] = B, paint[3][c] = clamp255(B - k_dist[d]);
            }
            int e = choose(paint, px, all, 16, holes, sel);
            if (e < best) {
                const int hi2 = a[0] >> 2, lo2 = a[0] & 3; // red runs over: that says T
                u64 v = opaque | (u64)(hi2 + lo2 > 3 ? 7 : 0) << 61 | (u64)hi2 << 59 | (u64)(hi2 + lo2 > 3 ? 0 : 1) << 58 | (u64)lo2 << 56;
                v |= (u64)a[1] << 52 | (u64)a[2] << 48 | (u64)b[0] << 44 | (u64)b[1] << 40 | (u64)b[2] << 36 | (u64)(d >> 1) << 34 | (u64)(d & 1) << 32;
                best = e, out = v | planes(sel);
            }
            if ((na >= nb) != (d & 1)) continue; // the order of the colours is the distance's last bit
            for (int c = 0; c < 3; c++) {
                const int A = a[c] * 17, B = b[c] * 17;
                paint[0][c] = clamp255(A + k_dist[d]), paint[1][c] = clamp255(A - k_dist[d]), paint[2][c] = clamp255(B + k_dist[d]), paint[3][c] = clamp255(B - k_dist[d]);
            }
            e = choose(paint, px, all, 16, holes, sel);
            if (e < best) {
                const int g3 = a[1] >> 1, x = (a[1] & 1) << 1 | a[2] >> 3, y = (a[2] & 7) >> 1; // green runs over: H
                u64 v = opaque | (u64)(g3 >= 4) << 63 | (u64)a[0] << 59 | (u64)g3 << 56 | (u64)(x + y > 3 ? 7 : 0) << 53 | (u64)x << 51;
                v |= (u64)(x + y > 3 ? 0 : 1) << 50 | (u64)(a[2] & 7) << 47 | (u64)b[0] << 43 | (u64)b[1] << 39 | (u64)b[2] << 35;
                v |= (u64)(d >> 2) << 34 | (u64)(d >> 1 & 1) << 32;
                best = e, out = v | planes(sel);
            }
        }
    }
    return out;
}

void alpha_ramp(const u8 *b, u8 *out) { // 16 values of a BC3 alpha / BC4 block
    int v[8] = {b[0], b[1]};
    if (v[0] > v[1]) for (int i = 1; i < 7; i++) v[i + 1] = ((7 - i) * v[0] + i * v[1]) / 7;
    else {
        for (int i = 1; i < 5; i++) v[i + 1] = ((5 - i) * v[0] + i * v[1]) / 5;
        v[6] = 0, v[7] = 255;
    }
    u64 bits = 0;
    for (int i = 0; i < 6; i++) bits |= (u64)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; i++) out[i] = (u8)v[bits >> (3 * i) & 7];
}

void blocks(u8 *data, size_t bytes, int format) {
    const size_t eb = format == OSK_TEX_UBC1 || format == OSK_TEX_UBC4 ? 8 : 16, total = bytes / eb;
    constexpr size_t RUN = 256;
    std::vector<u32> img(RUN * 16), back(RUN * 16);
    std::vector<u64> enc(RUN * 2);
    double err = 0;
    for (size_t at = 0; at < total; at += RUN) {
        const size_t n = std::min(RUN, total - at), w = n * 4;
        u8 *src = data + at * eb;
        std::vector<Px> px(n * 16);
        for (size_t i = 0; i < n; i++) {
            const u8 *b = src + i * eb;
            u8 c[16][4], r[16], g[16];
            if (format == OSK_TEX_UBC4 || format == OSK_TEX_UBC5) {
                alpha_ramp(b, r);
                if (format == OSK_TEX_UBC5) alpha_ramp(b + 8, g);
                for (int k = 0; k < 16; k++) c[k][0] = r[k], c[k][1] = format == OSK_TEX_UBC5 ? g[k] : 0, c[k][2] = 0, c[k][3] = 255;
            } else {
                oska::bc1_decode_block(format == OSK_TEX_UBC1 ? b : b + 8, c, format != OSK_TEX_UBC1);
                if (format == OSK_TEX_UBC3) { alpha_ramp(b, r); for (int k = 0; k < 16; k++) c[k][3] = r[k]; }
                if (format == OSK_TEX_UBC2) for (int k = 0; k < 16; k++) c[k][3] = (u8)((b[k >> 1] >> ((k & 1) * 4) & 15) * 17);
            }
            for (int k = 0; k < 16; k++) {
                px[i * 16 + (size_t)k] = {c[k][0], c[k][1], c[k][2], c[k][3]};
                img[(size_t)(k >> 2) * w + i * 4 + (size_t)(k & 3)] = (u32)c[k][2] | (u32)c[k][1] << 8 | (u32)c[k][0] << 16 | (u32)c[k][3] << 24; // BGRA
            }
        }
        if (format == OSK_TEX_UBC1) {
            CompressEtc2Rgb(img.data(), enc.data(), (u32)n, w, true);
            for (size_t i = 0; i < n; i++) {
                bool hole = false;
                for (int k = 0; k < 16; k++) hole |= !px[i * 16 + (size_t)k].a;
                if (!hole && __builtin_bswap64(enc[i]) >> 33 & 1) continue;
                enc[i] = __builtin_bswap64(encode_a1(&px[i * 16]));
            }
        } else if (format == OSK_TEX_UBC4) CompressEacR(img.data(), enc.data(), (u32)n, w);
        else if (format == OSK_TEX_UBC5) CompressEacRg(img.data(), enc.data(), (u32)n, w);
        else CompressEtc2Rgba(img.data(), enc.data(), (u32)n, w, true);
        if (g_verify) {
            if (format == OSK_TEX_UBC1) DecodeRGB(enc.data(), back.data(), (int)w, 4);
            else if (format == OSK_TEX_UBC4) DecodeR(enc.data(), back.data(), (int)w, 4);
            else if (format == OSK_TEX_UBC5) DecodeRG(enc.data(), back.data(), (int)w, 4);
            else DecodeRGBA(enc.data(), back.data(), (int)w, 4);
            for (size_t i = 0; i < n * 16; i++) {
                const Px &p = px[i];
                const size_t block = i / 16, k = i % 16;
                if (format == OSK_TEX_UBC1) { // blocks with holes are not for this decoder
                    bool hole = false;
                    for (int j = 0; j < 16; j++) hole |= !px[block * 16 + (size_t)j].a;
                    if (hole) continue;
                }
                const u32 d = back[(k >> 2) * w + block * 4 + (k & 3)];
                const int r = (int)(d & 255) - p.r, g = (int)(d >> 8 & 255) - p.g, bl = (int)(d >> 16 & 255) - p.b;
                err += format == OSK_TEX_UBC4 ? 3. * r * r : format == OSK_TEX_UBC5 ? 1.5 * (r * r + g * g) : (double)(r * r + g * g + bl * bl);
            }
        }
        std::memcpy(src, enc.data(), n * eb);
    }
    std::lock_guard<std::mutex> l(g_lock);
    g_error[format] += err, g_texels[format] += total * 16;
}

bool is_bc(u32 f) { return f >= OSK_TEX_UBC1 && f <= OSK_TEX_UBC5; }

struct Job { u8 *data; size_t bytes; int format; };

bool pak(const std::filesystem::path &path, unsigned jobs) {
    const int fd = open(path.c_str(), O_RDWR);
    struct stat st;
    if (fd < 0 || fstat(fd, &st)) { std::perror(path.c_str()); return false; }
    if ((size_t)st.st_size < sizeof(OskPakHeader)) { close(fd); return true; }
    u8 *p = (u8 *)mmap(nullptr, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) { std::perror(path.c_str()); return false; }
    OskPakHeader *h = (OskPakHeader *)p;
    std::vector<Job> todo;
    size_t bytes = 0, cubes = 0;
    if (h->magic == OSK_PAK_MAGIC && h->version == OSK_PAK_VERSION && h->reserved[4] == DONE) { munmap(p, (size_t)st.st_size); return true; }
    if (h->magic == OSK_PAK_MAGIC && h->version == OSK_PAK_VERSION && h->toc_offset + h->entry_count * sizeof(OskPakEntry) <= (u64)st.st_size) {
        const OskPakEntry *e = (const OskPakEntry *)(p + h->toc_offset);
        std::vector<u64> seen;
        for (u32 i = 0; i < h->entry_count; i++) {
            if (e[i].flags & OSK_PAK_F_LZ4 || e[i].size < 64 || e[i].offset + e[i].size > (u64)st.st_size) continue;
            u8 *d = p + e[i].offset;
            if (e[i].size >= sizeof(OskTextureHeader) && *(u32 *)d == OSK_TEXTURE_MAGIC) {
                const OskTextureHeader *t = (const OskTextureHeader *)d;
                if (!is_bc(t->format)) continue;
                if (t->flags & OSK_TEXF_CUBE) { cubes++; continue; }
                if ((u64)t->data_offset + t->data_size > e[i].size) { std::fprintf(stderr, "%s: texture %u is cut off\n", path.c_str(), i); continue; }
                seen.push_back(e[i].offset);
                todo.push_back({d + t->data_offset, t->data_size, t->format});
            } else if (e[i].type == OSK_ASSET_TEXTAIL) {
                const OskTexTailHeader *t = (const OskTexTailHeader *)d;
                const OskTexTailEntry *q = (const OskTexTailEntry *)(d + t->entry_offset);
                for (u32 k = 0; k < t->entry_count; k++)
                    if (is_bc(q[k].format) && !(q[k].flags & OSK_TEXF_CUBE)) todo.push_back({d + t->data_offset + q[k].tail_offset, q[k].tail_size, q[k].format});
            }
        }
        std::sort(todo.begin(), todo.end(), [](const Job &a, const Job &b) { return a.data < b.data; }); // entries may share their data
        todo.erase(std::unique(todo.begin(), todo.end(), [](const Job &a, const Job &b) { return a.data == b.data; }), todo.end());
        for (const Job &j : todo) bytes += j.bytes;
        std::atomic<size_t> next{0};
        std::vector<std::thread> pool;
        for (unsigned t = 0; t < jobs; t++)
            pool.emplace_back([&] { for (size_t i; (i = next++) < todo.size();) blocks(todo[i].data, todo[i].bytes, todo[i].format); });
        for (auto &t : pool) t.join();
        h->reserved[4] = DONE;
        std::printf("%-28s %6zu textures, %5zu MB%s\n", path.filename().c_str(), todo.size(), bytes >> 20, cubes ? (" (" + std::to_string(cubes) + " cube maps left)").c_str() : "");
        std::fflush(stdout);
    }
    munmap(p, (size_t)st.st_size);
    return true;
}
} // namespace

int main(int argc, char **argv) {
    unsigned jobs = std::max(1u, std::thread::hardware_concurrency());
    std::string dir;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--jobs" && i + 1 < argc) jobs = (unsigned)std::max(1, std::atoi(argv[++i]));
        else if (a == "--verify") g_verify = true;
        else dir = a;
    }
    if (dir.empty()) { std::fprintf(stderr, "usage: osk-etc2 [--jobs N] [--verify] DATA_FOLDER\n"); return 2; }
    std::vector<std::filesystem::path> paks;
    for (const auto &e : std::filesystem::directory_iterator(dir))
        if (e.is_regular_file() && e.path().extension() == ".osk") paks.push_back(e.path());
    std::sort(paks.begin(), paks.end());
    bool ok = !paks.empty();
    for (const auto &p : paks) ok &= pak(p, jobs);
    if (g_verify)
        for (int f = 1; f < 6; f++)
            if (g_texels[f]) std::printf("UBC%d: %.1f dB\n", f, 10 * std::log10(255. * 255. * 3. * (double)g_texels[f] / std::max(1., g_error[f])));
    if (!ok) return 1;
    FILE *f = std::fopen((std::filesystem::path(dir) / "etc2.txt").c_str(), "w");
    if (!f) return 1;
    std::fputs("The textures of the paks in this folder are ETC2 (osk-etc2).\n", f);
    return std::fclose(f) ? 1 : 0;
}
