// Tramas VFL sinteticas, como las manda un ESP32-C5 con ESPsoup (orden VFM, docs/espsoup-c5.md del firmware): para
// c5_video_test y el C5 falso de c5_backend_test
#pragma once
#include <cstdint>
#include <cstdio>
#include <stdexcept>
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
// tip y blank: los niveles del sincronismo y del negro, en kHz respecto al LO de la placa (el firmware los manda con
// su signo, "host orientation"); por defecto, los de un VTX casi en su canal (sincronismo abajo, 1,4 MHz de
// profundidad, como los medidos con el C5)
inline std::string frame(int seq, const std::vector<Line> &lines, unsigned st = 3, bool goodCrc = true, int tip = 0,
                         int blank = 1400) {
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
    std::snprintf(head, sizeof head, "VFL %d 123456 %zu %d 0 %08x %d %d %u\n", seq, lines.size(), kPx, crc, tip,
                  blank, st);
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

// Lineas comprimidas (VFZ, orden VFMZ 1 del firmware pitscope-c5): el codificador como lo describe el firmware
// (vfz_enc en demod_dsp.h, docs/espsoup-c5.md), escrito aparte, sin su tabla. Pixel i: d = x - pred, r = |d|/q
// redondeado (medios hacia arriba) con el signo de d, pred += r*q; u = 2r (r >= 0) o -2r - 1; Rice con k: u >> k unos,
// un cero y los k bits bajos de u; si u >> k >= 20, veinte unos y u en 10 bits. Los bits, el mas bajo primero
inline std::string zBits(const std::vector<uint8_t> &x, unsigned q, unsigned k) {
    std::string out;
    uint32_t acc = 0;
    unsigned used = 0;
    const auto put = [&](uint32_t code, unsigned len) {
        for (unsigned i = 0; i < len; ++i) {
            acc |= ((code >> i) & 1u) << used;
            if (++used == 8) out += char(acc), acc = 0, used = 0;
        }
    };
    put(x[0], 8);
    int pred = x[0];
    for (size_t i = 1; i < x.size(); ++i) {
        const int d = int(x[i]) - pred, a = d < 0 ? -d : d;
        const int r = (2 * a + int(q)) / (2 * int(q));
        pred += d < 0 ? -r * int(q) : r * int(q);
        const uint32_t u = r == 0 ? 0 : d < 0 ? 2 * r - 1 : 2 * r;
        if ((u >> k) < 20) {
            put((1u << (u >> k)) - 1u, u >> k);
            put(0, 1);
            put(u, k);
        } else {
            put((1u << 20) - 1u, 20);
            put(u, 10);
        }
    }
    if (used) out += char(acc);
    return out;
}

// La comprobacion de una trama VFZ (en lugar del CRC32): palabras de 32 bits little endian, la ultima con ceros;
// a = su suma, b = la suma de las a sucesivas; a ^ (b girado 16 bits)
inline uint32_t zSum(const std::string &p) {
    uint32_t a = 0, b = 0;
    for (size_t i = 0; i < p.size(); i += 4) {
        uint32_t w = 0;
        for (size_t j = 0; j < 4 && i + j < p.size(); ++j) w |= uint32_t(uint8_t(p[i + j])) << (8 * j);
        a += w;
        b += a;
    }
    return a ^ (b << 16 | b >> 16);
}

struct ZLine {
    int number = 0;
    uint8_t flags = 0;
    std::vector<uint8_t> px;
    unsigned q = 1, k = 0;
};

// un registro: u16 linea, u8 flags, u8 campo, u16 t16, u8 len y len bytes (q, k y los bits). El firmware sube q hasta
// que len cabe en su byte: una prueba con una linea que no cabe esta mal hecha
inline std::string zRecord(const ZLine &l) {
    const std::string body = std::string{char(l.q), char(l.k)} + zBits(l.px, l.q, l.k);
    if (body.size() > 255) throw std::length_error("VFZ: la linea no cabe en un registro (len > 255)");
    return std::string{char(l.number & 0xff), char(l.number >> 8), char(l.flags), char(0), char(0x11), char(0x11),
                       char(body.size())} +
           body;
}

// una trama: "VFZ seq t_us nlines px gap sum tip blank st bytes" y sus bytes
inline std::string zFrame(int seq, const std::vector<ZLine> &lines, unsigned st = 3, bool goodSum = true) {
    std::string payload;
    for (const ZLine &l : lines) payload += zRecord(l);
    uint32_t sum = zSum(payload);
    if (!goodSum) sum ^= 1;
    char head[128];
    std::snprintf(head, sizeof head, "VFZ %d 123456 %zu %zu 0 %08x 2950 2600 %u %zu\n", seq, lines.size(),
                  lines.empty() ? size_t(kPx) : lines[0].px.size(), sum, st, payload.size());
    return head + payload;
}

// como palPictures, comprimidas (q 1: sin perdidas)
inline std::string zPalPictures(int n, uint8_t level, unsigned st = 3) {
    std::vector<ZLine> all;
    const std::vector<uint8_t> px(kPx, level);
    for (int i = 0; i < n; ++i) {
        for (int l = 23; l <= 310; ++l) all.push_back({l, 0, px});
        for (int l = 336; l <= 623; ++l) all.push_back({l, 0, px});
    }
    all.push_back({1, 0, px});
    std::string out;
    for (size_t i = 0, seq = 1; i < all.size(); i += 64, ++seq)
        out += zFrame(int(seq), std::vector<ZLine>(all.begin() + i, all.begin() + std::min(all.size(), i + 64)), st);
    return out;
}

// Un campo comprimido: en JPEG (VFJ, puente ESP32-P4 de pitscope-c5, orden P4JPEG): "VFJ seq t_us filas px faltan crc
// calidad campo estado tip blank bytes" y sus bytes
inline std::string jpegFrame(int seq, const std::string &jpeg, int rows, int px, unsigned state = 0,
                             bool goodCrc = true, char kind = 'J') {
    uint32_t crc = c5::crc32(reinterpret_cast<const uint8_t *>(jpeg.data()), jpeg.size());
    if (!goodCrc) crc ^= 1;
    char head[128];
    std::snprintf(head, sizeof head, "VF%c %d 123456 %d %d 0 %08x 80 %d %u -2100 350 %zu\n", kind, seq, rows, px, crc,
                  seq & 255, state, jpeg.size());
    return head + jpeg;
}
// En H.264 (VFH, orden P4H264); 16 en el estado: una imagen entera
inline std::string h264Frame(int seq, const std::string &data, int rows, int px, unsigned state, bool goodCrc = true) {
    return jpegFrame(seq, data, rows, px, state, goodCrc, 'H');
}

}  // namespace vfl
