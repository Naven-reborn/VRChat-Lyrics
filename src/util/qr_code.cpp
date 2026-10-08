#include "qr_code.h"

#include <algorithm>
#include <climits>
#include <cstdlib>

// 结构参照 ISO/IEC 18004 与 Nayuki 的 QR 生成器;只保留登录二维码用得到的部分。
namespace util {
namespace {

constexpr int kMaxVersion = 10;
// ISO/IEC 18004 Table 9, versions 1-10. Row 0 = ECC L, row 1 = ECC M.
constexpr int kEccPerBlock[2][kMaxVersion + 1] = {
    {-1,  7, 10, 15, 20, 26, 18, 20, 24, 30, 18},
    {-1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26},
};
constexpr int kBlocks[2][kMaxVersion + 1] = {
    {-1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 4},
    {-1, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5},
};
constexpr int kFormatBits[2] = {1, 0}; // L = 01, M = 00

struct Grid {
    int size = 0;
    std::vector<uint8_t> dark, function;
    void Set(int x, int y, bool d) {
        dark[(size_t)y * size + x] = d;
        function[(size_t)y * size + x] = 1;
    }
};

int RawModules(int ver) {
    int result = (16 * ver + 128) * ver + 64;
    if (ver >= 2) {
        const int align = ver / 7 + 2;
        result -= (25 * align - 10) * align - 55;
        if (ver >= 7) result -= 36;
    }
    return result;
}

int DataCodewords(int ver, int ecl) {
    return RawModules(ver) / 8 - kEccPerBlock[ecl][ver] * kBlocks[ecl][ver];
}

uint8_t GfMul(uint8_t x, uint8_t y) {
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return (uint8_t)z;
}

std::vector<uint8_t> RsDivisor(int degree) {
    std::vector<uint8_t> result((size_t)degree);
    result.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (size_t j = 0; j < result.size(); ++j) {
            result[j] = GfMul(result[j], root);
            if (j + 1 < result.size()) result[j] ^= result[j + 1];
        }
        root = GfMul(root, 0x02);
    }
    return result;
}

std::vector<uint8_t> RsRemainder(const std::vector<uint8_t>& data, const std::vector<uint8_t>& divisor) {
    std::vector<uint8_t> result(divisor.size());
    for (uint8_t b : data) {
        const uint8_t factor = b ^ result[0];
        result.erase(result.begin());
        result.push_back(0);
        for (size_t i = 0; i < result.size(); ++i) result[i] ^= GfMul(divisor[i], factor);
    }
    return result;
}

std::vector<int> AlignmentPositions(int ver, int size) {
    if (ver == 1) return {};
    const int count = ver / 7 + 2;
    const int step = (ver * 8 + count * 3 + 5) / (count * 4 - 4) * 2;
    std::vector<int> result;
    for (int i = 0, pos = size - 7; i < count - 1; ++i, pos -= step) result.insert(result.begin(), pos);
    result.insert(result.begin(), 6);
    return result;
}

void DrawFinder(Grid& g, int cx, int cy) {
    for (int dy = -4; dy <= 4; ++dy)
        for (int dx = -4; dx <= 4; ++dx) {
            const int x = cx + dx, y = cy + dy;
            if (x < 0 || y < 0 || x >= g.size || y >= g.size) continue;
            const int dist = std::max(std::abs(dx), std::abs(dy));
            g.Set(x, y, dist != 2 && dist != 4);
        }
}

void DrawAlignment(Grid& g, int cx, int cy) {
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx)
            g.Set(cx + dx, cy + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
}

void DrawFormat(Grid& g, int ecl, int mask) {
    const int data = kFormatBits[ecl] << 3 | mask;
    int rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int bits = (data << 10 | rem) ^ 0x5412;
    auto bit = [&](int i) { return ((bits >> i) & 1) != 0; };
    for (int i = 0; i <= 5; ++i) g.Set(8, i, bit(i));
    g.Set(8, 7, bit(6));
    g.Set(8, 8, bit(7));
    g.Set(7, 8, bit(8));
    for (int i = 9; i < 15; ++i) g.Set(14 - i, 8, bit(i));
    for (int i = 0; i < 8; ++i) g.Set(g.size - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; ++i) g.Set(8, g.size - 15 + i, bit(i));
    g.Set(8, g.size - 8, true);
}

void DrawVersion(Grid& g, int ver) {
    if (ver < 7) return;
    int rem = ver;
    for (int i = 0; i < 12; ++i) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    const long bits = (long)ver << 12 | rem;
    for (int i = 0; i < 18; ++i) {
        const bool b = ((bits >> i) & 1) != 0;
        const int a = g.size - 11 + i % 3, c = i / 3;
        g.Set(a, c, b);
        g.Set(c, a, b);
    }
}

void DrawFunctionPatterns(Grid& g, int ver, int ecl) {
    for (int i = 0; i < g.size; ++i) {
        g.Set(6, i, i % 2 == 0);
        g.Set(i, 6, i % 2 == 0);
    }
    DrawFinder(g, 3, 3);
    DrawFinder(g, g.size - 4, 3);
    DrawFinder(g, 3, g.size - 4);
    const auto pos = AlignmentPositions(ver, g.size);
    const int n = (int)pos.size();
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
            if ((i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0)) continue;
            DrawAlignment(g, pos[i], pos[j]);
        }
    DrawFormat(g, ecl, 0); // placeholder, rewritten after masking
    DrawVersion(g, ver);
}

void PlaceCodewords(Grid& g, const std::vector<uint8_t>& data) {
    size_t i = 0;
    for (int right = g.size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < g.size; ++vert)
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const bool upward = ((right + 1) & 2) == 0;
                const int y = upward ? g.size - 1 - vert : vert;
                const size_t k = (size_t)y * g.size + x;
                if (!g.function[k] && i < data.size() * 8) {
                    g.dark[k] = (data[i >> 3] >> (7 - (int)(i & 7))) & 1;
                    ++i;
                }
            }
    }
}

// XOR mask; applying the same mask twice restores the grid.
void ApplyMask(Grid& g, int mask) {
    for (int y = 0; y < g.size; ++y)
        for (int x = 0; x < g.size; ++x) {
            bool invert = false;
            switch (mask) {
                case 0: invert = (x + y) % 2 == 0; break;
                case 1: invert = y % 2 == 0; break;
                case 2: invert = x % 3 == 0; break;
                case 3: invert = (x + y) % 3 == 0; break;
                case 4: invert = (x / 3 + y / 2) % 2 == 0; break;
                case 5: invert = x * y % 2 + x * y % 3 == 0; break;
                case 6: invert = (x * y % 2 + x * y % 3) % 2 == 0; break;
                default: invert = ((x + y) % 2 + x * y % 3) % 2 == 0; break;
            }
            const size_t k = (size_t)y * g.size + x;
            if (invert && !g.function[k]) g.dark[k] ^= 1;
        }
}

long Penalty(const Grid& g) {
    const int n = g.size;
    auto at = [&](int x, int y) { return g.dark[(size_t)y * n + x] != 0; };
    long score = 0;
    // N1: runs of five or more same-coloured modules.
    for (int vertical = 0; vertical < 2; ++vertical)
        for (int a = 0; a < n; ++a) {
            int run = 1;
            for (int b = 1; b <= n; ++b) {
                const bool same = b < n && (vertical ? at(a, b) == at(a, b - 1) : at(b, a) == at(b - 1, a));
                if (same) { ++run; continue; }
                if (run >= 5) score += run - 2;
                run = 1;
            }
        }
    // N2: 2x2 blocks.
    for (int y = 0; y + 1 < n; ++y)
        for (int x = 0; x + 1 < n; ++x) {
            const bool c = at(x, y);
            if (c == at(x + 1, y) && c == at(x, y + 1) && c == at(x + 1, y + 1)) score += 3;
        }
    // N3: finder-like 1:1:3:1:1 runs next to four light modules.
    static const bool a1[11] = {1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0};
    static const bool a2[11] = {0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1};
    for (int a = 0; a < n; ++a)
        for (int b = 0; b + 11 <= n; ++b) {
            bool h1 = true, h2 = true, v1 = true, v2 = true;
            for (int k = 0; k < 11; ++k) {
                h1 = h1 && at(b + k, a) == a1[k];
                h2 = h2 && at(b + k, a) == a2[k];
                v1 = v1 && at(a, b + k) == a1[k];
                v2 = v2 && at(a, b + k) == a2[k];
            }
            score += 40L * (h1 + h2 + v1 + v2);
        }
    // N4: dark/light balance.
    long dark = 0;
    for (uint8_t m : g.dark) dark += m;
    const long total = (long)n * n;
    score += ((std::labs(dark * 20 - total * 10) + total - 1) / total - 1) * 10;
    return score;
}

} // namespace

bool EncodeQr(const std::string& text, QrCode& out) {
    for (int ecl : {1, 0}) {
        for (int ver = 1; ver <= kMaxVersion; ++ver) {
            const int count_bits = ver <= 9 ? 8 : 16;
            const int capacity = DataCodewords(ver, ecl) * 8;
            if (4 + count_bits + (long long)text.size() * 8 > capacity) continue;

            std::vector<uint8_t> bits;
            auto append = [&](uint32_t value, int count) {
                for (int i = count - 1; i >= 0; --i) bits.push_back((value >> i) & 1);
            };
            append(0x4, 4); // byte mode
            append((uint32_t)text.size(), count_bits);
            for (unsigned char c : text) append(c, 8);
            append(0, std::min(4, capacity - (int)bits.size()));
            append(0, (8 - (int)bits.size() % 8) % 8);
            for (uint8_t pad = 0xEC; (int)bits.size() < capacity; pad ^= 0xEC ^ 0x11) append(pad, 8);
            std::vector<uint8_t> data(bits.size() / 8);
            for (size_t i = 0; i < bits.size(); ++i) data[i >> 3] |= (uint8_t)(bits[i] << (7 - (i & 7)));

            // Split into blocks, append Reed-Solomon ECC, then interleave.
            const int blocks = kBlocks[ecl][ver], ecc_len = kEccPerBlock[ecl][ver];
            const int raw = RawModules(ver) / 8;
            const int short_blocks = blocks - raw % blocks, short_len = raw / blocks;
            const auto divisor = RsDivisor(ecc_len);
            std::vector<std::vector<uint8_t>> parts;
            for (int i = 0, k = 0; i < blocks; ++i) {
                const int data_len = short_len - ecc_len + (i < short_blocks ? 0 : 1);
                std::vector<uint8_t> block(data.begin() + k, data.begin() + k + data_len);
                k += data_len;
                const auto ecc = RsRemainder(block, divisor);
                if (i < short_blocks) block.push_back(0);
                block.insert(block.end(), ecc.begin(), ecc.end());
                parts.push_back(std::move(block));
            }
            std::vector<uint8_t> codewords;
            for (size_t i = 0; i < parts[0].size(); ++i)
                for (int j = 0; j < blocks; ++j)
                    if (i != (size_t)(short_len - ecc_len) || j >= short_blocks) codewords.push_back(parts[j][i]);

            Grid g;
            g.size = ver * 4 + 17;
            g.dark.assign((size_t)g.size * g.size, 0);
            g.function.assign((size_t)g.size * g.size, 0);
            DrawFunctionPatterns(g, ver, ecl);
            PlaceCodewords(g, codewords);
            int best = 0;
            long best_score = LONG_MAX;
            for (int mask = 0; mask < 8; ++mask) {
                ApplyMask(g, mask);
                DrawFormat(g, ecl, mask);
                const long score = Penalty(g);
                if (score < best_score) { best_score = score; best = mask; }
                ApplyMask(g, mask);
            }
            ApplyMask(g, best);
            DrawFormat(g, ecl, best);
            out.size = g.size;
            out.modules = std::move(g.dark);
            return true;
        }
    }
    out = {};
    return false;
}

}
