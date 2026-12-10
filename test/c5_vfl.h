// Tramas VFL sinteticas, como las manda un ESP32-C5 con ESPsoup (orden VFM, docs/espsoup-c5.md del firmware): para
// c5_video_test y el C5 falso de c5_backend_test
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "c5_sweep.h"  // c5::crc32

namespace vfl {

struct Line {
    int number = 0;     // ITU; 0 = sin sincronismo vertical
    uint8_t flags = 0;  // 32 = NTSC
    uint8_t level = 64;  // todos sus pixeles: 0 sincronismo, 64 negro, 213 blanco
};

constexpr int kPx = 48;

// una trama: cabecera de texto y nlines x (8 + px) bytes con su CRC32
inline std::string frame(int seq, const std::vector<Line> &lines, unsigned st = 3, bool goodCrc = true) {
    std::string payload;
    for (const Line &l : lines) {
        payload += char(l.number & 0xff);
        payload += char(l.number >> 8);
        payload += char(l.flags);
        payload += char(0);                    // field_count
        payload += std::string(4, char(0x11));  // t16
        payload += std::string(kPx, char(l.level));
    }
    uint32_t crc = c5::crc32(reinterpret_cast<const uint8_t *>(payload.data()), payload.size());
    if (!goodCrc) crc ^= 1;
    char head[128];
    std::snprintf(head, sizeof head, "VFL %d 123456 %zu %d 0 %08x 2950 2600 %u\n", seq, lines.size(), kPx, crc, st);
    return head + payload;
}

// Una linea con color (VFC, ESPsoup VFMCOLOR): sus cseg pares U/V, todos iguales (en pasos de luma: 149 = blanco)
struct Color {
    int number = 0;
    uint8_t flags = 0;  // 4 = rafaga debil (sin color), 32 = NTSC
    int8_t u = 0, v = 0;
    uint8_t burst = 32;  // amplitud de la rafaga (la nominal)
};

constexpr int kCseg = 16;

// una trama de color: "VFC seq t_us n 2+2*cseg every crc step" y n x (10 + 2*cseg) bytes con su CRC32
inline std::string colorFrame(int seq, const std::vector<Color> &lines, bool goodCrc = true) {
    std::string payload;
    for (const Color &c : lines) {
        payload += char(c.number & 0xff);
        payload += char(c.number >> 8);
        payload += char(c.flags);
        payload += char(c.burst);
        payload += std::string(4, char(0x11));  // t16
        payload += char(0);                     // fase de la rafaga
        payload += char(0);                     // fase de referencia
        for (int i = 0; i < kCseg; ++i) payload += {char(c.u), char(c.v)};
    }
    uint32_t crc = c5::crc32(reinterpret_cast<const uint8_t *>(payload.data()), payload.size());
    if (!goodCrc) crc ^= 1;
    char head[128];
    std::snprintf(head, sizeof head, "VFC %d 123456 %zu %d 29 %08x 2\n", seq, lines.size(), 2 + 2 * kCseg, crc);
    return head + payload;
}

// n imagenes PAL enteras (las lineas activas de los dos campos), de un gris (level) y en tramas de 64 lineas; al
// final, la linea 1 de la siguiente (la que completa la ultima)
inline std::string palPictures(int n, uint8_t level, unsigned st = 3) {
    std::vector<Line> all;
    for (int i = 0; i < n; ++i) {
        for (int l = 23; l <= 310; ++l) all.push_back({l, 0, level});
        for (int l = 336; l <= 623; ++l) all.push_back({l, 0, level});
    }
    all.push_back({1, 0, level});
    std::string out;
    for (size_t i = 0, seq = 1; i < all.size(); i += 64, ++seq)
        out += frame(int(seq), std::vector<Line>(all.begin() + i, all.begin() + std::min(all.size(), i + 64)), st);
    return out;
}

}  // namespace vfl
