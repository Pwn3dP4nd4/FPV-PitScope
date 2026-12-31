// Video FM del ESP32-C5 (src/c5_video.cpp): la orden VFM, la lectura de sus tramas VFL (sinteticas, como las
// describe docs/espsoup-c5.md del firmware) y el montaje de las imagenes con sus lineas.
//   c5_video_test        todos los casos; sale con 1 si alguno falla
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

#include "c5_video.h"
#include "c5_vfl.h"

using namespace c5;

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-70s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

using vfl::Line;
using vfl::kPx;

std::vector<VideoFrame> feedAll(VideoReader &r, const std::string &bytes, size_t chunk) {
    std::vector<VideoFrame> out;
    for (size_t i = 0; i < bytes.size(); i += chunk) {
        auto got = r.feed(bytes.data() + i, std::min(chunk, bytes.size() - i));
        out.insert(out.end(), got.begin(), got.end());
    }
    return out;
}

void commands() {
    check(videoCommand(false, false) == "VFM 2 2 48 0 0 1 900",
          "VFM fluido: 20 MS/s, 48 px, PAL/NTSC solo, sin VBI, 900 kB/s");
    check(videoCommand(true, false) == "VFM 2 2 40 0 0 1 900 16 0 2",
          "VFM fluido con color: 40 px (caben todas las lineas), 16 U/V por linea, cada cuantas lo decide el C5");
    check(videoCommand(false, true) == "VFM 2 2 96 0 0 1 900", "VFM nitido: 96 px (la mitad de las lineas)");
    check(videoCommand(true, true) == "VFM 2 2 96 0 0 1 900 16 0 2", "VFM nitido con color: 96 px");
    // pitscope-c5 (VFMZ + VFMBS): con 96 px llegan casi todas las lineas, asi que fluido es 96 y nitido 128
    check(videoCommand(false, true, true) == "VFM 2 2 128 0 0 1 900", "pitscope-c5, nitido: 128 px");
    check(videoCommand(true, true, true) == "VFM 2 2 128 0 0 1 900 16 0 2", "pitscope-c5, nitido con color: 128 px");
    check(videoCommand(false, false, true) == "VFM 2 2 96 0 0 1 900", "pitscope-c5, fluido: 96 px");
    check(videoCommand(true, false, true) == "VFM 2 2 96 0 0 1 900 16 0 2", "pitscope-c5, fluido con color: 96 px");
    check(jpegVideoCommand(true) == "VFM 2 2 256 0 0 1 0 16 0 2" && jpegVideoCommand(false) == "VFM 2 2 256 0 0 1 0",
          "puente ESP32-P4: 256 px y sin limite (el USB lo cuida el puente)");
    check(tuneCommand(5658) == "FREQ 5656", "el LO, 2 MHz por debajo de la portadora");
    check(tuneCommand(5658.4) == "FREQ 5656", "a MHz enteros");
}

void reader() {
    VideoReader r;
    const std::string bytes = "OK VFM 20000000 2 48 0 0 1 900000 8192\n" +
                              vfl::frame(1, {{23, 0, 213}, {24, 0, 64}}) + vfl::frame(2, {{336, 0, 100}}, 1, false) +
                              vfl::frame(3, {{25, 0, 0}}, 7) + "END VFM 3 12 0 0 4 4 0 stop\n";
    const auto frames = feedAll(r, bytes, 7);  // a trozos que parten cabeceras y datos
    check(frames.size() == 2, "las tramas con el CRC bien (2 de 3)");
    check(r.badFrames() == 1, "la del CRC mal se cuenta");
    if (frames.size() == 2) {
        check(frames[0].lines.size() == 2 && frames[0].lines[0].line == 23 && frames[0].lines[1].line == 24,
              "sus lineas, con su numero");
        check(frames[0].lines[0].px.size() == size_t(kPx) && frames[0].lines[0].px[5] == 213, "y sus pixeles");
        check(frames[0].st == 3 && frames[1].st == 7, "el estado de cada trama (st)");
    }
    VideoReader c;  // el color llega en sus tramas (VFC), entre las del brillo
    const std::string bytes2 = vfl::frame(1, {{23, 0, 213}}) + vfl::colorFrame(2, {{23, 0, 40, -20}, {24, 4, 1, 1}}) +
                               vfl::colorFrame(3, {{25, 0, 1, 1}}, false);
    const auto mixed = feedAll(c, bytes2, 5);
    check(mixed.size() == 2 && c.badFrames() == 1, "color: sus tramas se leen; con el CRC mal, se cuentan");
    if (mixed.size() == 2) {
        const auto &col = mixed[1].color;
        check(mixed[1].lines.empty() && col.size() == 2 && col[0].line == 23 && col[1].flags == 4,
              "color: cada linea con su numero y sus flags");
        check(col[0].uv.size() == 2 * vfl::kCseg && col[0].uv[0] == 40 && col[0].uv[1] == -20,
              "color: sus pares U/V, con signo");
    }
    VideoReader e;
    e.feed("ERR vfm_busy\n", 13);
    check(e.error() == "vfm_busy", "un ERR se guarda");
    VideoReader g;  // basura antes (lo que quedara de un barrido): no impide leer lo siguiente
    const std::string junk = std::string(3000, 'x') + "\n" + vfl::frame(1, {{23, 0, 213}});
    check(feedAll(g, junk, 512).size() == 1, "tras basura, la siguiente trama se lee");
    VideoReader t;  // lo ultimo de un barrido (sin \n) pegado delante de la primera trama del video
    check(feedAll(t, "\x05\xff" "barrido" + vfl::frame(1, {{23, 0, 213}}), 64).size() == 1,
          "lo que queda de otra cosa delante de una cabecera no la tapa");
}

// Lineas comprimidas (VFZ, VFMZ 1): se leen como las VFL. Las tramas llegan a trozos y con las de color en medio; con
// la suma mal o un registro roto, se tiran y se cuentan
void compressed() {
    // calculado a mano con la descripcion del firmware: la linea 100, 4 px (10 11 9 9), q 1, k 0. Bits tras el primer
    // pixel (0x0a): +1 -> u 2 -> 110; -2 -> u 3 -> 1110; 0 -> 0: 0x3b. Suma de las palabras 0x00000064 0x01041111
    // 0x003b0a00: a 0x013f1b75, b 0x02432d4e, a ^ (b girado 16) = 0x2c711936
    const std::string hand = std::string("VFZ 1 5 1 4 0 2c711936 2950 2600 3 11\n") +
                             std::string("\x64\x00\x00\x00\x11\x11\x04\x01\x00\x0a\x3b", 11);
    check(vfl::zRecord({100, 0, {10, 11, 9, 9}}) == hand.substr(hand.find('\n') + 1),
          "el codificador de las pruebas da lo mismo que a mano");
    VideoReader h;
    const auto one = h.feed(hand.data(), hand.size());
    check(one.size() == 1 && h.badFrames() == 0, "VFZ a mano: se lee, con su suma");
    if (one.size() == 1)
        check(one[0].st == 3 && one[0].lines.size() == 1 && one[0].lines[0].line == 100 &&
                  one[0].lines[0].px == std::vector<uint8_t>({10, 11, 9, 9}),
              "VFZ a mano: su linea, su estado y sus 4 pixeles");

    // ida y vuelta: cambios suaves, saltos (con k 0, codigos de escape) y los extremos; sin perdidas (q 1) y con q 6
    std::vector<uint8_t> ramp, jumps;
    for (int i = 0; i < 96; ++i) ramp.push_back(uint8_t(64 + i));
    for (int i = 0; i < 96; ++i) jumps.push_back(i % 16 == 5 ? 0 : i % 16 == 13 ? 255 : 120);  // len cabe en un byte
    const std::string bytes = vfl::zFrame(1, {{23, 0, ramp, 1, 1}, {24, 0, jumps, 1, 0}}) +
                              vfl::colorFrame(2, {{23, 0, 40, -20}}) + vfl::zFrame(3, {{25, 0, ramp, 6, 2}}, 1, false) +
                              vfl::zFrame(4, {{336, 32, jumps, 6, 3}, {337, 32, ramp, 6, 1}}, 7);
    VideoReader r;
    const auto frames = feedAll(r, bytes, 7);
    check(frames.size() == 3 && r.badFrames() == 1, "VFZ: las tramas con la suma bien (3 de 4, una de color)");
    if (frames.size() != 3) return;
    check(frames[0].lines.size() == 2 && frames[0].lines[0].px == ramp && frames[0].lines[1].px == jumps,
          "VFZ con q 1: los pixeles tal cual (tambien con saltos de 0 a 255)");
    check(frames[1].color.size() == 1 && frames[1].lines.empty(), "VFZ: el color, entre medias, en su trama");
    const auto &lossy = frames[2].lines;
    bool near = lossy.size() == 2 && lossy[0].line == 336 && lossy[0].flags == 32 && frames[2].st == 7;
    for (size_t l = 0; near && l < 2; ++l)
        for (size_t i = 0; i < 96; ++i)
            near = near && std::abs(int(lossy[l].px[i]) - int((l ? ramp : jumps)[i])) <= 3;
    check(near, "VFZ con q 6: cada pixel a menos de q/2 del original, con su numero y flags");

    // registros rotos con la suma bien (no deberian llegar, pero no se fia): se tiran sin leer de mas
    std::string shortRec = vfl::zRecord({30, 0, ramp, 1, 0});
    shortRec[6] = char(5);  // len: menos bytes que los 96 pixeles
    shortRec.resize(7 + 5);
    std::string badK = vfl::zRecord({31, 0, ramp, 1, 0});
    badK[8] = char(10);  // k > 9
    VideoReader b;
    for (const std::string &rec : {shortRec, badK}) {
        char head[128];
        std::snprintf(head, sizeof head, "VFZ 9 5 1 96 0 %08x 2950 2600 3 %zu\n", vfl::zSum(rec), rec.size());
        const std::string f = head + rec + vfl::zFrame(10, {{32, 0, ramp, 1, 0}});
        const auto got = b.feed(f.data(), f.size());
        check(got.size() == 1 && got[0].lines[0].line == 32, "VFZ con un registro roto: se tira, y la siguiente se lee");
    }
    check(b.badFrames() == 2, "y se cuentan");
}

std::vector<Image> addLines(Picture &p, const std::vector<Line> &lines, const std::vector<vfl::Color> &color = {}) {
    VideoFrame f;
    for (const Line &l : lines) f.lines.push_back(VideoLine{l.number, l.flags, std::vector<uint8_t>(kPx, l.level)});
    for (const vfl::Color &c : color) {
        ColorLine cl{c.number, c.flags, c.burst, {}};
        for (int i = 0; i < vfl::kCseg; ++i) cl.uv.insert(cl.uv.end(), {c.u, c.v});
        f.color.push_back(cl);
    }
    return p.add(f);
}

// Una imagen PAL entera de un gris (level) con color en unas pocas lineas (como llega: una de cada ~29); la devuelve
// al empezar la siguiente
Image palWith(Picture &p, uint8_t level, const std::vector<vfl::Color> &color) {
    std::vector<Line> lines;
    for (int l = 23; l <= 310; ++l) lines.push_back({l, 0, level});
    for (int l = 336; l <= 623; ++l) lines.push_back({l, 0, level});
    addLines(p, lines, color);
    const auto done = addLines(p, {{1, 0, level}});
    return done.empty() ? Image{} : done[0];
}

// El color de un pixel (fila, columna) de una imagen con color: {R, G, B}
std::vector<int> rgbAt(const Image &g, int row, int col) {
    const size_t i = (size_t(row) * g.width + col) * 3;
    return {g.rgb[i], g.rgb[i + 1], g.rgb[i + 2]};
}

// Las lineas de un campo PAL (1: 23-310, filas pares; 2: 336-623, impares), todas de un gris
std::vector<Line> field(int which, uint8_t level) {
    std::vector<Line> v;
    for (int l = which == 1 ? 23 : 336; l <= (which == 1 ? 310 : 623); ++l) v.push_back({l, 0, level});
    return v;
}

// Una imagen con esas lineas; la devuelve al empezar la siguiente
Image picture(Picture &p, std::vector<Line> lines) {
    addLines(p, lines);
    const auto done = addLines(p, {{1, 0, lines.empty() ? uint8_t(64) : lines[0].level}});
    return done.empty() ? Image{} : done[0];
}
std::vector<Line> both(uint8_t one, uint8_t two) {
    auto v = field(1, one);
    const auto t = field(2, two);
    v.insert(v.end(), t.begin(), t.end());
    return v;
}
int px(const Image &g, int row) { return g.px.empty() ? -1 : int(g.px[size_t(row) * g.width + kPx / 2]); }

// Nitida: llega solo una parte de las lineas. Las filas que no llegaron: con la escena quieta, siguen como estaban;
// si se mueve, salen de sus vecinas de esta imagen (sin los cortes de mezclar dos imagenes)
void missingRows() {
    Picture p;
    const Image first = picture(p, both(64, 120));
    const Image still = picture(p, field(1, 64));
    check(std::abs(px(still, 1) - px(first, 1)) <= 2, "faltan filas, escena quieta: siguen como estaban");
    const Image moved = picture(p, field(1, 213));
    check(px(moved, 0) > 240 && px(moved, 1) > 200, "faltan filas, la escena se mueve: de sus vecinas (sin cortes)");
}

// El brillo trae ruido (medido: 6-8 pasos): donde la escena esta quieta se promedia con la imagen anterior; un cambio
// grande pasa entero
void denoise() {
    Picture p;
    const Image a = picture(p, both(120, 120));
    const Image b = picture(p, both(126, 126));
    check(px(b, 0) > px(a, 0) && px(b, 0) < (126 - 64) * 255 / 149,
          "temblor pequeno, quieta: suavizado con la anterior");
    const Image c = picture(p, both(213, 213));
    check(px(c, 0) == 255 && px(c, 1) == 255, "un cambio grande pasa entero (sin estela)");
}

void color() {
    Picture gray;
    check(palWith(gray, 139, {}).rgb.empty(), "sin lineas de color: en grises (como antes)");
    // gris medio (Y = 0,5) con V > 0 (rojo): R arriba, G y B abajo; tambien en las filas sin color propio
    Picture red;
    const Image r = palWith(red, 139, {{23, 0, 0, 40}, {100, 0, 0, 40}, {400, 0, 0, 40}});
    check(r.rgb.size() == size_t(r.width) * r.height * 3, "con color: RGB, del tamano de la imagen");
    if (r.rgb.empty()) return;
    const auto mid = rgbAt(r, 300, kPx / 2);
    check(mid[0] > 150 && mid[1] < 110 && mid[2] < 135, "V > 0: rojo (tambien en una fila sin color propio)");
    check(std::abs(rgbAt(r, 0, 0)[0] - mid[0]) < 30, "el color llega a los bordes de la imagen");
    // U > 0 (azul)
    Picture blue;
    const auto b = rgbAt(palWith(blue, 139, {{50, 0, 40, 0}, {360, 0, 40, 0}}), 200, 10);
    check(b[2] > 150 && b[0] < 135, "U > 0: azul");
    // el color se guarda de una imagen a otra (cada imagen trae color en unas pocas filas)
    const Image again = palWith(red, 139, {});
    check(!again.rgb.empty() && rgbAt(again, 300, 10)[0] > 150, "la imagen siguiente sigue con el color guardado");
    // control de color: con el doble de rafaga (el VTX llega con mas), la mitad de color
    Picture strong;
    const auto s = rgbAt(palWith(strong, 139, {{50, 0, 0, 40, 64}, {360, 0, 0, 40, 64}}), 200, 10);
    check(std::abs((s[0] - s[1]) - (mid[0] - mid[1]) / 2) < 10, "rafaga doble: la mitad de color (control de color)");
    // rafaga debil (camara en blanco y negro): sin color
    Picture weak;
    check(palWith(weak, 139, {{23, 4, 0, 40}, {336, 4, 0, 40}}).rgb.empty(), "rafaga debil: en grises");
}

void picture() {
    Picture p;
    check(addLines(p, {{23, 0, 213}, {24, 0, 120}, {336, 0, 64}}).empty(), "nada hasta acabar la imagen");
    const auto done = addLines(p, {{0, 0, 213}, {1, 0, 64}});  // la numeracion vuelve a empezar: imagen nueva
    check(done.size() == 1, "al volver a la linea 1, una imagen");
    if (done.size() != 1) return;
    const Image &g = done[0];
    check(g.width == kPx && g.height == 576, "PAL: 48 x 576");
    const auto at = [&g](int row) { return int(g.px[size_t(row) * g.width + 3]); };
    check(at(0) == 255, "linea 23 (campo 1): la primera fila, blanca");
    check(at(1) == 0, "linea 336 (campo 2): la segunda, negra");
    check(at(2) > 90 && at(2) < 100, "linea 24: la tercera, gris ((120-64)*255/149)");
    check(at(3) == at(2) && at(575) == at(2), "las que no llegaron, como la de encima");

    // el C5 da la vuelta a 256 con lo mas blanco (medido: las letras del OSD llegan con 0..20, la pared con 140)
    Picture w;
    addLines(w, {{23, 0, 5}, {336, 0, 50}});
    const auto wrapped = addLines(w, {{1, 0, 64}});
    check(wrapped.size() == 1 && wrapped[0].px[3] == 255, "nivel 5 (blanco que dio la vuelta): blanco");
    check(wrapped.size() == 1 && wrapped[0].px[size_t(kPx) + 3] == 0, "nivel 50 (un poco bajo el negro): negro");

    Picture n;
    addLines(n, {{21, 32, 213}, {284, 32, 64}});
    const auto ntsc = addLines(n, {{1, 32, 64}});
    check(ntsc.size() == 1 && ntsc[0].height == 484, "NTSC: 484 filas");
    check(ntsc.size() == 1 && ntsc[0].px[size_t(ntsc[0].width)] == 0, "linea 284 (21 + 263): la segunda fila");

    Picture z;
    check(addLines(z, {{0, 0, 213}, {0, 0, 64}}).empty(), "sin sincronismo vertical (linea 0): nada");
}

}  // namespace

// Cuanto se aparta el VTX del canal visto, con los niveles de la trama (como el off_mhz del RTL8812BU): el centro de la
// excursion, a 1,75 profundidades de sincronismo sobre el, respecto al LO (tuneCommand: los MHz enteros del canal
// menos 2)
void offset() {
    c5::VideoReader r;
    const std::string f = vfl::frame(1, {{23, 0, 64}}, 3, true, -695, 845);
    const auto frames = r.feed(f.data(), f.size());
    check(frames.size() == 1 && frames[0].tipKhz == -695 && frames[0].blankKhz == 845,
          "desplazamiento: la trama trae tip y blank (kHz)");
    // en su canal, 5847 (LO 5845; sincronismo abajo, 1,54 MHz de profundidad como el VTX NTSC medido con el RTL): 0
    check(std::fabs(c5::carrierOffsetMhz(-695, 845, 5847)) < 0.01, "desplazamiento: en su canal, 0");
    // con el sincronismo arriba (polaridad invertida, 1 MHz de profundidad), el mismo centro: 0
    check(std::fabs(c5::carrierOffsetMhz(3750, 2750, 5847)) < 0.01, "desplazamiento: polaridad invertida, igual");
    // Lecturas reales del C5 con un VTX en 5843,2 (escaneo), cada 5 s (registro del 20/12/2026). El C5 no mide niveles
    // mas alla de unos 3,9 MHz de su LO: visto en B7 se pierde la punta (sale encima del negro) y en F6 el negro se
    // queda en el tope
    struct Reading {
        int tip, blank;
    };
    const auto within = [](double carrier, double want, double tol, std::initializer_list<Reading> rs) {
        bool ok = true;
        for (const Reading &r : rs) ok = ok && std::fabs(c5::carrierOffsetMhz(r.tip, r.blank, carrier) - want) < tol;
        return ok;
    };
    check(within(5843.2, 0, 0.4, {{-9, 1337}, {-244, 1147}, {-274, 1024}, {-53, 1392}}),
          "desplazamiento real: en su canal (R6), 0");
    check(within(5847, 5843.2 - 5847, 0.5,
                 {{-8, -2811}, {-216, -2574}, {-142, -2718}, {-187, -2601}, {-432, -2719}, {-240, -2770}, {-67, -2829},
                  {-697, -2524}, {-369, -2412}, {-786, -2602}}),
          "desplazamiento real: 3,8 MHz por debajo (B7, sin la punta), -3,8");
    check(within(5840, 5843.2 - 5840, 0.5,
                 {{2667, 3930}, {3029, 3924}, {3082, 3160}, {2714, 3974}, {3067, 3635}, {2769, 3953}}),
          "desplazamiento real: 3,2 MHz por encima (F6, el negro en el tope), +3,2");
    // un canal con decimales (el piloto medido, 5843,3): el LO en 5841, el VTX en su sitio a 2,3 MHz de el: 0
    check(std::fabs(c5::carrierOffsetMhz(-395, 1145, 5843.3)) < 0.01, "desplazamiento: canal con decimales, 0");
}

// Un campo en JPEG del puente ESP32-P4 (VFJ): se da sin descomprimir, y fieldLines pone cada fila en su linea
void jpegFields() {
    const std::string data("\xff\xd8\nVFL 1 2\n\xff\xd9", 13);  // con algo como una cabecera dentro
    const std::string bytes = vfl::jpegFrame(0, data, 240, 256, 6) + vfl::jpegFrame(1, data, 240, 256, 4, false) +
                              vfl::colorFrame(2, {{23, 0, 40, -20}}) + vfl::jpegFrame(2, data, 288, 256);
    VideoReader r;
    const auto f = feedAll(r, bytes, 7);
    check(f.size() == 3 && r.badFrames() == 1, "VFJ: los campos con el CRC bien (2 de 3) y el color de entre medias");
    if (f.size() != 3) return;
    check(std::string(f[0].field.data.begin(), f[0].field.data.end()) == data && f[0].field.width == 256 &&
              f[0].field.height == 240 && f[0].field.second && f[0].field.ntsc,
          "VFJ: el JPEG tal cual, su tamano, segundo campo y NTSC");
    check(f[0].st == 7 && f[0].tipKhz == -2100 && f[0].blankKhz == 350 && f[2].st == 3 && !f[2].field.second,
          "VFJ: enganchado, la norma y los niveles");
    VideoReader broken;
    const std::string huge = "VFJ 1 2 240 256 0 00000000 80 1 0 0 0 99999999\n" + vfl::frame(1, {{23, 0, 64}});
    check(feedAll(broken, huge, 64).size() == 1 && broken.badFrames() == 1, "VFJ de un tamano absurdo: se salta");

    std::vector<uint8_t> px;
    for (int row = 0; row < 240; ++row) px.insert(px.end(), 4, uint8_t(row == 239 ? 10 : 100 + row % 50));
    const auto odd = fieldLines({4, 240, true, true, false, {}}, px);
    check(odd.size() == 242 && odd.front().line == 284 && odd.back().line == 525 && odd[1].line == 285 &&
              odd[1].px[0] == 100 && odd[2].px[0] == 101 && odd[1].flags == c5::kLineNtsc,
          "NTSC: la fila 0 es la linea 285, con su numero");
    check(odd[0].px == odd[1].px, "NTSC: la primera linea, que el puente no manda, como la 285");
    check(odd[241].px[0] == 40, "un nivel que el JPEG dejo muy bajo es negro, no el blanco que da la vuelta");
    const auto pal = fieldLines({4, 288, false, false, false, {}}, std::vector<uint8_t>(4 * 288, 213));
    check(pal.size() == 288 && pal.front().line == 23 && pal.back().line == 310, "PAL: lineas 23 a 310");
}

// Los campos en H.264 (VFH): si se pierde uno, los dos flujos esperan a su siguiente imagen entera
void h264Fields() {
    const auto passes = [](const std::string &bytes) {
        VideoReader r;
        c5::H264Gate gate;
        std::string out;
        for (const auto &f : feedAll(r, bytes, 9)) out += f.field.h264 && gate.pass(f.field) ? 'x' : '.';
        return out;
    };
    const auto field = [](int seq, bool key, bool good = true) {
        return vfl::h264Frame(seq, "\nVFJ", 240, 544, 12u + 2u * unsigned(seq % 2) + (key ? 16u : 0u), good);
    };
    std::string whole, broken, late;
    for (int i = 0; i < 6; ++i) whole += field(i, i < 2);
    for (int i = 0; i < 10; ++i) broken += field(i, i < 2 || i == 6 || i == 7, i != 3);
    for (int i = 5; i < 10; ++i) late += field(i, i == 8 || i == 9);
    check(passes(whole) == "xxxxxx", "VFH: todos valen si no falta ninguno");
    check(passes(broken) == "xxx..xxxx", "VFH: tras perder uno, ninguno hasta las imagenes enteras");
    check(passes(late) == "...xx", "VFH: empezando a medias, desde las enteras");
    VideoReader grey;
    check(feedAll(grey, vfl::h264Frame(0, "ab", 240, 544, 4), 9).empty() && grey.badFrames() == 1,
          "VFH en gris: no los hay");
}

// Los colores del H.264: negro en 0 y blanco en 255
void nv12Colours() {
    const auto rgb = [](uint8_t y, uint8_t u, uint8_t v) {
        const auto px = c5::nv12ToRgb({y, y, y, y, u, v}, 2, 2);
        return px.size() == 12 ? std::array<int, 3>{px[9], px[10], px[11]} : std::array<int, 3>{-1, -1, -1};
    };
    const auto near = [](std::array<int, 3> a, std::array<int, 3> b) {
        return std::abs(a[0] - b[0]) < 3 && std::abs(a[1] - b[1]) < 3 && std::abs(a[2] - b[2]) < 3;
    };
    check(near(rgb(0, 128, 128), {0, 0, 0}) && near(rgb(255, 128, 128), {255, 255, 255}), "NV12: el negro y el blanco");
    check(near(rgb(76, 85, 255), {254, 0, 0}) && near(rgb(29, 255, 107), {0, 0, 254}), "NV12: el rojo y el azul");
    check(c5::nv12ToRgb({1, 2, 3}, 2, 2).empty(), "NV12 que no es de ese tamano: nada");
}

// Un campo en color del puente (VFJ con 8 en el estado, orden P4RAW): 544 px, y dos campos entrelazados son una imagen
void colorFields() {
    const std::string data("\xff\xd8\xff\xd9", 4);
    VideoReader r;
    const auto f = feedAll(r, vfl::jpegFrame(0, data, 240, 544, 12) + vfl::jpegFrame(1, data, 240, 544, 4), 7);
    check(f.size() == 1 && f[0].field.colour && f[0].field.ntsc && f[0].field.width == 544 && r.badFrames() == 1,
          "VFJ en color: 544 px; en gris, mas de 256 no los manda nadie");

    // cada campo, de un color, con la fila 10 en blanco y los margenes de los lados (sin imagen) en rojo
    const auto field = [](const CodedField &f, uint8_t blue, int margin) {
        std::vector<uint8_t> px;
        for (int row = 0; row < f.height; ++row)
            for (int x = 0; x < f.width; ++x) {
                const bool edge = x < margin || x >= f.width - margin;
                const std::array<uint8_t, 3> rgb = edge        ? std::array<uint8_t, 3>{255, 0, 0}
                                                   : row == 10 ? std::array<uint8_t, 3>{255, 255, 255}
                                                               : std::array<uint8_t, 3>{0, 0, blue};
                px.insert(px.end(), rgb.begin(), rgb.end());
            }
        return px;
    };
    const auto at = [](const Image &g, int row, int x) {
        const uint8_t *p = &g.rgb[(size_t(row) * g.width + x) * 3];
        return std::array<int, 3>{p[0], p[1], p[2]};
    };
    const CodedField one{544, 240, false, true, true, {}}, two{544, 240, true, true, true, {}};
    c5::FieldPair pair;
    check(!pair.add(one, field(one, 100, 9)), "un campo solo aun no es una imagen");
    const auto g = pair.add(two, field(two, 200, 9));
    check(g && g->width == 526 && g->height == 484 && g->rgb.size() == size_t(526 * 484 * 3),
          "dos campos NTSC: 484 filas, sin los margenes negros");
    if (!g) return;
    check(at(*g, 100, 0) == std::array<int, 3>{0, 0, 100} && at(*g, 101, 525) == std::array<int, 3>{0, 0, 200},
          "entrelazados: las filas pares, del primero; las impares, del segundo");
    // la fila 10 del primero es la linea 32 y la del segundo, la 295: las mismas filas que en gris (fieldLines)
    check(at(*g, 22, 5)[0] == 255 && at(*g, 23, 5)[0] == 255 && at(*g, 24, 5)[0] == 0 && at(*g, 21, 5)[0] == 0,
          "la linea 295, justo debajo de la 32");

    check(!pair.add(one, field(one, 50, 9)), "la siguiente empieza de nuevo");
    const auto alone = pair.add(one, field(one, 60, 9));
    check(alone && at(*alone, 100, 5)[2] == 50 && at(*alone, 101, 5)[2] == 50,
          "sin segundo campo (una camara que no entrelaza): la imagen, con cada fila repetida");

    const CodedField pal1{544, 288, false, false, true, {}}, pal2{544, 288, true, false, true, {}};
    c5::FieldPair other;
    other.add(pal1, field(pal1, 10, 12));
    const auto p = other.add(pal2, field(pal2, 20, 12));
    check(p && p->width == 520 && p->height == 576 && at(*p, 0, 0)[2] == 10 && at(*p, 575, 519)[2] == 20,
          "PAL: 576 filas");
    check(!other.add(pal1, std::vector<uint8_t>(30)) && !other.add(pal2, field(pal2, 20, 12)),
          "un campo de otro tamano no se usa, ni el segundo sin su primero");
}

int main() {
    commands();
    reader();
    offset();
    compressed();
    jpegFields();
    colorFields();
    h264Fields();
    nv12Colours();
    picture();
    color();
    missingRows();
    denoise();
    std::printf(failures ? "\n%d FALLOS\n" : "\nTODO OK\n", failures);
    return failures ? 1 : 0;
}
