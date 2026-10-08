#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace util {

// QR Code Model 2 encoder: byte mode, versions 1-10, ECC level M (falls back
// to L when the text does not fit). Enough for login URLs (~130 bytes -> v8).
// modules is row-major, 1 = dark. Quiet zone is not included.
struct QrCode {
    int size = 0;
    std::vector<uint8_t> modules;
    bool Dark(int x, int y) const { return modules[(size_t)y * size + x] != 0; }
};

bool EncodeQr(const std::string& text, QrCode& out);

}
