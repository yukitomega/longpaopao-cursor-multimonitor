#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace shu {

// Zero-dependency lossless PNG writer (uncompressed zlib blocks) for preview/contact sheets.
inline bool writePngRGBA(const std::string& path, int w, int h, const uint8_t* rgba) {
    auto writeBE32 = [](std::vector<uint8_t>& out, uint32_t v) {
        out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        out.push_back(static_cast<uint8_t>(v & 0xFF));
    };

    auto crc32 = [](const uint8_t* data, size_t len) -> uint32_t {
        uint32_t c = 0xFFFFFFFFu;
        for (size_t i = 0; i < len; ++i) {
            c ^= data[i];
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
        }
        return c ^ 0xFFFFFFFFu;
    };

    auto adler32 = [](const uint8_t* data, size_t len) -> uint32_t {
        uint32_t s1 = 1, s2 = 0;
        for (size_t i = 0; i < len; ++i) {
            s1 = (s1 + data[i]) % 65521u;
            s2 = (s2 + s1) % 65521u;
        }
        return (s2 << 16) | s1;
    };

    auto pushChunk = [&](std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& body) {
        writeBE32(out, static_cast<uint32_t>(body.size()));
        size_t start = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), body.begin(), body.end());
        uint32_t crc = crc32(out.data() + start, out.size() - start);
        writeBE32(out, crc);
    };

    // Build filtered scanlines (filter 0 = None)
    size_t rowBytes = static_cast<size_t>(w) * 4;
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(h) * (rowBytes + 1));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        const uint8_t* row = rgba + static_cast<size_t>(y) * rowBytes;
        raw.insert(raw.end(), row, row + rowBytes);
    }

    // Wrap raw data in valid stored zlib stream (65535-byte blocks)
    std::vector<uint8_t> z;
    z.push_back(0x78);
    z.push_back(0x01);
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t chunk = std::min<size_t>(65535, raw.size() - pos);
        bool finalBlock = (pos + chunk == raw.size());
        z.push_back(finalBlock ? 0x01 : 0x00);
        uint16_t len = static_cast<uint16_t>(chunk);
        uint16_t nlen = static_cast<uint16_t>(~len);
        z.push_back(static_cast<uint8_t>(len & 0xFF));
        z.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        z.push_back(static_cast<uint8_t>(nlen & 0xFF));
        z.push_back(static_cast<uint8_t>((nlen >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + chunk);
        pos += chunk;
    }
    writeBE32(z, adler32(raw.data(), raw.size()));

    std::vector<uint8_t> png;
    static constexpr uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    png.insert(png.end(), sig, sig + 8);

    std::vector<uint8_t> ihdr;
    writeBE32(ihdr, static_cast<uint32_t>(w));
    writeBE32(ihdr, static_cast<uint32_t>(h));
    ihdr.push_back(8); // bit depth
    ihdr.push_back(6); // RGBA
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    pushChunk(png, "IHDR", ihdr);
    pushChunk(png, "IDAT", z);
    pushChunk(png, "IEND", {});

    FILE* fp = nullptr;
#ifdef _MSC_VER
    if (fopen_s(&fp, path.c_str(), "wb") != 0 || !fp) return false;
#else
    fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
#endif
    bool ok = (std::fwrite(png.data(), 1, png.size(), fp) == png.size());
    if (std::fclose(fp) != 0) ok = false;
    return ok;
}

} // namespace shu
