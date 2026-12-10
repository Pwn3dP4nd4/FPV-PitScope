// Video FM del ESP32-C5 (src/c5_video.cpp): la orden VFM, la lectura de sus tramas VFL (sinteticas, como las
// describe docs/espsoup-c5.md del firmware) y el montaje de las imagenes con sus lineas.
//   c5_video_test        todos los casos; sale con 1 si alguno falla
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "c5_sweep.h"  // c5::crc32
#include "c5_video.h"

using namespace c5;

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-70s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

struct Line {
    int number = 0;     // ITU; 0 = sin sincronismo vertical
    uint8_t flags = 0;  // 32 = NTSC
    uint8_t level = 64;  // todos sus pixeles: 0 sincronismo, 64 negro, 213 blanco
};

constexpr int kPx = 48;

// una trama VFL como la manda el C5: cabecera de texto y nlines x (8 + px) bytes con su CRC32
std::string vfl(int seq, const std::vector<Line> &lines, unsigned st = 3, bool goodCrc = true) {
    std::string payload;
    for (const Line &l : lines) {
        payload += char(l.number & 0xff);
        payload += char(l.number >> 8);
        payload += char(l.flags);
        payload += char(0);                    // field_count
        payload += std::string(4, char(0x11));  // t16
        payload += std::string(kPx, char(l.level));
    }
    uint32_t crc = crc32(reinterpret_cast<const uint8_t *>(payload.data()), payload.size());
    if (!goodCrc) crc ^= 1;
    char head[128];
    std::snprintf(head, sizeof head, "VFL %d 123456 %zu %d 0 %08x 2950 2600 %u\n", seq, lines.size(), kPx, crc, st);
    return head + payload;
}

std::vector<VideoFrame> feedAll(VideoReader &r, const std::string &bytes, size_t chunk) {
    std::vector<VideoFrame> out;
    for (size_t i = 0; i < bytes.size(); i += chunk) {
        auto got = r.feed(bytes.data() + i, std::min(chunk, bytes.size() - i));
        out.insert(out.end(), got.begin(), got.end());
    }
    return out;
}

void commands() {
    check(videoCommand() == "VFM 2 2 48 0 0 1 850", "VFM: 20 MS/s, 48 px, PAL/NTSC solo, sin VBI, 850 kB/s");
    check(tuneCommand(5658) == "FREQ 5656", "el LO, 2 MHz por debajo de la portadora");
    check(tuneCommand(5658.4) == "FREQ 5656", "a MHz enteros");
}

void reader() {
    VideoReader r;
    const std::string bytes = "OK VFM 20000000 2 48 0 0 1 850000 8192\n" +
                              vfl(1, {{23, 0, 213}, {24, 0, 64}}) + vfl(2, {{336, 0, 100}}, 1, false) +
                              vfl(3, {{25, 0, 0}}, 7) + "END VFM 3 12 0 0 4 4 0 stop\n";
    const auto frames = feedAll(r, bytes, 7);  // a trozos que parten cabeceras y datos
    check(frames.size() == 2, "las tramas con el CRC bien (2 de 3)");
    check(r.badFrames() == 1, "la del CRC mal se cuenta");
    if (frames.size() == 2) {
        check(frames[0].lines.size() == 2 && frames[0].lines[0].line == 23 && frames[0].lines[1].line == 24,
              "sus lineas, con su numero");
        check(frames[0].lines[0].px.size() == size_t(kPx) && frames[0].lines[0].px[5] == 213, "y sus pixeles");
        check(frames[0].st == 3 && frames[1].st == 7, "el estado de cada trama (st)");
    }
    VideoReader e;
    e.feed("ERR vfm_busy\n", 13);
    check(e.error() == "vfm_busy", "un ERR se guarda");
    VideoReader g;  // basura antes (lo que quedara de un barrido): no impide leer lo siguiente
    const std::string junk = std::string(3000, 'x') + "\n" + vfl(1, {{23, 0, 213}});
    check(feedAll(g, junk, 512).size() == 1, "tras basura, la siguiente trama se lee");
}

std::vector<Gray> addLines(Picture &p, const std::vector<Line> &lines) {
    VideoFrame f;
    for (const Line &l : lines) f.lines.push_back(VideoLine{l.number, l.flags, std::vector<uint8_t>(kPx, l.level)});
    return p.add(f);
}

void picture() {
    Picture p;
    check(addLines(p, {{23, 0, 213}, {24, 0, 120}, {336, 0, 64}}).empty(), "nada hasta acabar la imagen");
    const auto done = addLines(p, {{0, 0, 213}, {1, 0, 64}});  // la numeracion vuelve a empezar: imagen nueva
    check(done.size() == 1, "al volver a la linea 1, una imagen");
    if (done.size() != 1) return;
    const Gray &g = done[0];
    check(g.width == kPx && g.height == 576, "PAL: 48 x 576");
    const auto at = [&g](int row) { return int(g.px[size_t(row) * g.width + 3]); };
    check(at(0) == 255, "linea 23 (campo 1): la primera fila, blanca");
    check(at(1) == 0, "linea 336 (campo 2): la segunda, negra");
    check(at(2) > 90 && at(2) < 100, "linea 24: la tercera, gris ((120-64)*255/149)");
    check(at(3) == at(2) && at(575) == at(2), "las que no llegaron, como la de encima");

    Picture n;
    addLines(n, {{21, 32, 213}, {283, 32, 213}});
    const auto ntsc = addLines(n, {{1, 32, 64}});
    check(ntsc.size() == 1 && ntsc[0].height == 484, "NTSC: 484 filas");
    check(ntsc.size() == 1 && ntsc[0].px[size_t(ntsc[0].width)] == 255, "linea 283: la segunda fila");

    Picture z;
    check(addLines(z, {{0, 0, 213}, {0, 0, 64}}).empty(), "sin sincronismo vertical (linea 0): nada");
}

}  // namespace

int main() {
    commands();
    reader();
    picture();
    std::printf(failures ? "\n%d FALLOS\n" : "\nTODO OK\n", failures);
    return failures ? 1 : 0;
}
