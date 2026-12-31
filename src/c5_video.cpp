#include "c5_video.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "c5_sweep.h"  // crc32, checksumOk, fromKey

namespace c5 {
namespace {

constexpr size_t kMaxLine = 1024;  // una linea de texto mas larga es basura: se tira
constexpr size_t kMaxLines = 4096;  // lineas por trama: mas, la cabecera esta rota
constexpr size_t kMaxPx = 256;      // lo mas que manda el firmware
constexpr size_t kMaxColorPx = 1024;  // de un campo en color: 544, y sitio para mas
constexpr size_t kRecord = 8;       // bytes de cada linea antes de sus pixeles
constexpr int kBlank = 64, kWhite = 213;  // niveles del C5
constexpr size_t kColorHead = 2;          // bytes de cada linea de color antes de sus U/V (las dos fases)
constexpr size_t kZRecord = 7;            // bytes de cada linea comprimida antes de los suyos (len, el ultimo)
constexpr size_t kMaxJpeg = 98304;        // lo que cabe en el puente (CODED_SIZE en su raw_video.c)
constexpr size_t kZMaxLen = 255;          // len es un byte
constexpr unsigned kZMaxK = 9, kZEscape = 20, kZEscapeBits = 10;
// Sin color nuevo durante estas imagenes (~2 s), en grises: la camara dejo de mandar color o el C5 ya no lo calcula
constexpr int kColorHold = 50;
// El C5 calcula el color de una sola linea y trae casi tanto ruido como color (medido con un VTX en R1: la misma linea
// cambia 10 pasos de una vez a otra, con el color en +-15): sin mas, franjas de colores. Se suaviza en vertical sobre
// tantas filas y el color nuevo de una fila pesa esto frente al que ya tenia. Elegido con esa grabacion: con 7 filas y
// sin mezclar, las franjas; con 15 y la mitad, casi limpio; mas (21 filas, una cuarta parte) apenas mejora y el color
// tarda mas en seguir al movimiento
constexpr int kColorRows = 15;
// kB/s por el USB (Full Speed, ~930 de verdad). Medido con un VTX en R1, 96 px: 850 -> 7150 lineas/s, 900 -> 7570,
// 930 -> 7800, sin errores de CRC; se deja margen para un ordenador lento o el movil por WebUSB. Con 40 px da igual:
// ya llegan todas las lineas (~14500/s)
constexpr int kUsbKBs = 900;
constexpr float kColorNew = 0.5f;
// Control de color (como el de un televisor): U/V a la rafaga nominal. Medido: un VTX llega con ~42, no 32
constexpr int kBurstNominal = 32, kBurstMin = 8;
// Cuanto cambia un pixel de una imagen a otra (0-255): hasta kStill es el ruido (medido: 6-8 pasos de 149, ~12),
// desde kMoving la escena se mueve; entre medias, a medias
constexpr int kStill = 12, kMoving = 36;
constexpr int kReach = 4;  // filas que se miran arriba y abajo para rellenar una que no llego

// Lineas activas de cada campo (ITU): PAL 23-310 y 336-623 (576 filas); NTSC 21-262 y 284-525 (484). La
// linea n + 263 va justo debajo de la n (medido con la placa y un VTX NTSC: la 285 encaja entre la 22 y la 23; con el
// segundo campo desde la 283, una pareja de filas mas abajo, el OSD salia con dientes)
struct Fields {
    int first1, first2, rows;
};
constexpr Fields kPal{23, 336, 576}, kNtsc{21, 284, 484};

// La fila de una linea; -1 si no es activa
int rowOf(int line, const Fields &f) {
    const int half = f.rows / 2;
    if (line >= f.first1 && line < f.first1 + half) return 2 * (line - f.first1);
    if (line >= f.first2 && line < f.first2 + half) return 2 * (line - f.first2) + 1;
    return -1;
}

// El C5 da la vuelta a 256 con lo mas blanco: las letras del OSD llegan con 0..20 en vez de pasar de 255 (medido con un
// VTX en R1: ningun nivel entre 240 y 255, y los de debajo de 24 en las columnas del OSD, junto al borde negro de las
// letras). El negro es 64 y su ruido no baja de ~48: por debajo de esto, blanco que dio la vuelta
constexpr int kWrapped = 40;

uint8_t luma(uint8_t level) {
    const int l = level < kWrapped ? level + 256 : level;
    return uint8_t(std::clamp((l - kBlank) * 255 / (kWhite - kBlank), 0, 255));
}

// La comprobacion de una trama VFZ: palabras de 32 bits little endian (la ultima con ceros), a = su suma, b = la suma
// de las a sucesivas; a ^ (b girado 16 bits)
uint32_t frameSum(const uint8_t *p, size_t n) {
    uint32_t a = 0, b = 0;
    for (size_t i = 0; i < n; i += 4) {
        uint32_t w = 0;
        for (size_t j = 0; j < 4 && i + j < n; ++j) w |= uint32_t(p[i + j]) << (8 * j);
        a += w;
        b += a;
    }
    return a ^ (b << 16 | b >> 16);
}

// Los bits de un registro VFZ, el mas bajo de cada byte primero; leer pasado el final es un registro roto
class Bits {
public:
    Bits(const uint8_t *p, size_t n) : p_(p), n_(n * 8) {}
    bool get(unsigned &bit) {
        if (pos_ >= n_) return false;
        bit = (p_[pos_ >> 3] >> (pos_ & 7)) & 1u;
        pos_++;
        return true;
    }
    bool get(unsigned bits, unsigned &v) {  // bits bits, el mas bajo primero
        v = 0;
        for (unsigned i = 0, b = 0; i < bits; ++i) {
            if (!get(b)) return false;
            v |= b << i;
        }
        return true;
    }

private:
    const uint8_t *p_;
    size_t n_, pos_ = 0;
};

// Un codigo: u >> k unos, un cero y los k bits bajos; veinte unos: u en 10 bits
bool riceCode(Bits &b, unsigned k, unsigned &u) {
    unsigned ones = 0, bit = 0;
    while (ones < kZEscape) {
        if (!b.get(bit)) return false;
        if (!bit) break;
        ones++;
    }
    if (ones == kZEscape) return b.get(kZEscapeBits, u);
    unsigned low = 0;
    if (!b.get(k, low)) return false;
    u = ones << k | low;
    return true;
}

// Los px pixeles de un registro VFZ (q, k y sus bits); false si esta roto
bool unpackLine(const uint8_t *o, size_t len, size_t px, std::vector<uint8_t> &x) {
    if (len < 3 || o[0] == 0 || o[1] > kZMaxK) return false;
    const int q = o[0];
    const unsigned k = o[1];
    Bits b(o + 2, len - 2);
    unsigned first = 0;
    if (!b.get(8, first)) return false;
    x.resize(px);
    int pred = int(first);
    x[0] = uint8_t(first);
    for (size_t i = 1; i < px; ++i) {
        unsigned u = 0;
        if (!riceCode(b, k, u)) return false;
        const int r = int((u + 1) >> 1);
        pred += (u & 1u) ? -r * q : r * q;  // la prediccion no se recorta: el pixel, si
        x[i] = uint8_t(std::clamp(pred, 0, 255));
    }
    return true;
}

}  // namespace

std::string videoCommand(bool color, bool sharp, bool fast) {
    const int px = fast ? (sharp ? kFastSharpPx : kFastSmoothPx) : sharp ? kSharpPx : color ? kColorPx : kVideoPx;
    char s[64];
    if (color) std::snprintf(s, sizeof s, "VFM 2 2 %d 0 0 1 %d %d 0 2", px, kUsbKBs, kColorSeg);
    else std::snprintf(s, sizeof s, "VFM 2 2 %d 0 0 1 %d", px, kUsbKBs);
    return s;
}

std::string jpegVideoCommand(bool color) {
    std::string s = "VFM 2 2 " + std::to_string(kMaxPx) + " 0 0 1 0";
    if (color) s += " " + std::to_string(kColorSeg) + " 0 2";
    return s;
}

int videoLoMhz(double carrierMhz) { return int(std::floor(carrierMhz)) - kVideoLoBelowMhz; }

double carrierOffsetMhz(int tipKhz, int blankKhz, double carrierMhz) {
    constexpr double kSwingMiddle = 1.75;  // en profundidades de sincronismo sobre la punta (src/radio/radio.cpp)
    // El C5 no mide niveles mas alla de unos 3,9 MHz de su LO (medido el 20/12/2026, VTX en 5843,2: visto en F6 el
    // negro se queda en 3924-3974 kHz; visto en B7 la punta sale encima del negro, a 2,4-2,8 MHz de el)
    constexpr int kLevelRangeKhz = 3800;
    // la profundidad del sincronismo: medida en su canal, 1298-1445 kHz (y 1540 la del VTX NTSC medido con el RTL);
    // fuera de [kMinDepthKhz, kMaxDepthKhz], uno de los dos niveles no es el de verdad
    constexpr double kDepthKhz = 1350;
    constexpr int kMinDepthKhz = 900, kMaxDepthKhz = 1700;
    const int depth = std::abs(blankKhz - tipKhz);
    const bool inRange = std::abs(tipKhz) < kLevelRangeKhz && std::abs(blankKhz) < kLevelRangeKhz;
    double centreKhz;
    if (inRange && depth >= kMinDepthKhz && depth <= kMaxDepthKhz)
        centreKhz = tipKhz + kSwingMiddle * (blankKhz - tipKhz);  // las dos, con cualquier polaridad
    else if (tipKhz < blankKhz)
        centreKhz = tipKhz + kSwingMiddle * kDepthKhz;  // el VTX por encima: el negro, en el tope
    else
        centreKhz = blankKhz + (kSwingMiddle - 1) * kDepthKhz;  // el VTX por debajo: la punta, perdida
    return centreKhz / 1000.0 + videoLoMhz(carrierMhz) - carrierMhz;
}

std::string tuneCommand(double carrierMhz) {
    char s[32];
    std::snprintf(s, sizeof s, "FREQ %d", videoLoMhz(carrierMhz));
    return s;
}

std::vector<VideoFrame> VideoReader::feed(const char *data, size_t n) {
    buf_.append(data, n);
    size_t pos = 0;
    for (;;) {
        if (wantPayload_) {
            if (buf_.size() - pos < need_) break;
            const auto *p = reinterpret_cast<const uint8_t *>(buf_.data() + pos);
            pos += need_;
            wantPayload_ = false;
            VideoFrame f{st_, tip_, blank_, {}, {}, {}};
            const bool ok = kind_ == Kind::Compressed ? checksumOk(frameSum(p, need_), crc_) && unpack(p, f)
                                                      : checksumOk(crc32(p, need_), crc_);
            if (!ok) {
                bad_++;
                continue;
            }
            done_.push_back(kind_ == Kind::Compressed ? std::move(f) : payload(p));
            continue;
        }
        const size_t nl = buf_.find('\n', pos);
        if (nl == std::string::npos) {
            if (buf_.size() - pos > kMaxLine) pos = buf_.size();
            break;
        }
        std::string l = buf_.substr(pos, nl - pos);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        pos = nl + 1;
        line(fromKey(l, {"VFL ", "VFC ", "VFZ ", "VFJ ", "VFH ", "ERR "}));
    }
    buf_.erase(0, pos);
    std::vector<VideoFrame> out;
    out.swap(done_);
    return out;
}

// Lo de una trama ya comprobada (su CRC): las lineas de brillo (VFL) o de color (VFC), o un campo comprimido (VFJ, VFH)
VideoFrame VideoReader::payload(const uint8_t *p) const {
    VideoFrame f{st_, tip_, blank_, {}, {}, {}};
    if (kind_ == Kind::Field) {
        f.field = field_;
        f.field.data.assign(p, p + need_);
        return f;
    }
    for (size_t i = 0; i < lines_; ++i, p += kRecord + px_) {
        const int number = p[0] | p[1] << 8;
        const uint8_t *data = p + kRecord;
        if (kind_ == Kind::Color)
            f.color.push_back(ColorLine{number, p[2], p[3], std::vector<int8_t>(data + kColorHead, data + px_)});
        else
            f.lines.push_back(VideoLine{number, p[2], std::vector<uint8_t>(data, data + px_)});
    }
    return f;
}

// Las lineas de una trama VFZ ya comprobada (su suma), una tras otra; justas para sus bytes
bool VideoReader::unpack(const uint8_t *p, VideoFrame &f) const {
    size_t off = 0;
    for (size_t i = 0; i < lines_; ++i) {
        if (need_ - off < kZRecord || need_ - off - kZRecord < p[off + 6]) return false;
        const uint8_t *r = p + off;
        VideoLine l{r[0] | r[1] << 8, r[2], {}};
        if (!unpackLine(r + kZRecord, r[6], px_, l.px)) return false;
        f.lines.push_back(std::move(l));
        off += kZRecord + r[6];
    }
    return off == need_;
}

void VideoReader::codedHeader(const std::string &l) {
    unsigned seq = 0, us = 0, rows = 0, px = 0, missing = 0, crc = 0, quality = 0, count = 0, state = 0, bytes = 0;
    int tip = 0, blank = 0;
    char kind = 0;
    if (std::sscanf(l.c_str(), "VF%c %u %u %u %u %u %x %u %u %u %d %d %u", &kind, &seq, &us, &rows, &px, &missing, &crc,
                    &quality, &count, &state, &tip, &blank, &bytes) != 13 ||
        (kind == 'H' && !(state & 8)) ||  // en H.264 solo los hay en color
        px == 0 || px > ((state & 8) ? kMaxColorPx : kMaxPx) || bytes == 0 || bytes > kMaxJpeg ||
        rows != ((state & 4) ? 240u : 288u)) {
        bad_++;
        return;
    }
    wantPayload_ = true;
    kind_ = Kind::Field;
    field_ = CodedField{int(px), int(rows), bool(state & 2), bool(state & 4), bool(state & 8), {},
                        kind == 'H', bool(state & 16), seq};
    need_ = bytes;
    crc_ = crc;
    st_ = kVideoLocked | kVideoVLocked | (field_.ntsc ? kVideoNtsc : 0);  // sin enganche no manda campos
    tip_ = tip;
    blank_ = blank;
}

void VideoReader::line(const std::string &l) {
    if (l.rfind("VFC ", 0) == 0) {
        unsigned seq = 0, us = 0, n = 0, rec = 0, every = 0, crc = 0, step = 0;
        if (std::sscanf(l.c_str(), "VFC %u %u %u %u %u %x %u", &seq, &us, &n, &rec, &every, &crc, &step) == 7 &&
            n <= kMaxLines && rec > kColorHead && rec <= kMaxPx && (rec - kColorHead) % 2 == 0) {
            wantPayload_ = true;
            kind_ = Kind::Color;
            lines_ = n;
            px_ = rec;
            need_ = n * (kRecord + rec);
            crc_ = crc;
        } else {
            bad_++;
        }
    } else if (l.rfind("VFL ", 0) == 0) {
        unsigned seq = 0, us = 0, nlines = 0, px = 0, gap = 0, crc = 0, st = 0;
        int tip = 0, blank = 0;
        if (std::sscanf(l.c_str(), "VFL %u %u %u %u %u %x %d %d %u", &seq, &us, &nlines, &px, &gap, &crc, &tip, &blank,
                        &st) == 9 &&
            nlines <= kMaxLines && px > 0 && px <= kMaxPx) {
            wantPayload_ = true;
            kind_ = Kind::Luma;
            lines_ = nlines;
            px_ = px;
            need_ = nlines * (kRecord + px);
            crc_ = crc;
            st_ = st;
            tip_ = tip;
            blank_ = blank;
        } else {
            bad_++;  // sin saber cuantos datos trae: lo que siga se salta hasta la siguiente linea valida
        }
    } else if (l.rfind("VFZ ", 0) == 0) {
        unsigned seq = 0, us = 0, nlines = 0, px = 0, gap = 0, sum = 0, st = 0, bytes = 0;
        int tip = 0, blank = 0;
        if (std::sscanf(l.c_str(), "VFZ %u %u %u %u %u %x %d %d %u %u", &seq, &us, &nlines, &px, &gap, &sum, &tip,
                        &blank, &st, &bytes) == 10 &&
            nlines <= kMaxLines && px > 0 && px <= kMaxPx && bytes <= nlines * (kZRecord + kZMaxLen)) {
            wantPayload_ = true;
            kind_ = Kind::Compressed;
            lines_ = nlines;
            px_ = px;
            need_ = bytes;
            crc_ = sum;
            st_ = st;
            tip_ = tip;
            blank_ = blank;
        } else {
            bad_++;
        }
    } else if (l.rfind("VFJ ", 0) == 0 || l.rfind("VFH ", 0) == 0) {
        codedHeader(l);
    } else if (l.rfind("ERR ", 0) == 0) {
        error_ = l.substr(4);
    }
}

namespace {

// La primera linea activa de un campo, y la fila del campo del puente para una linea: en NTSC manda 240 filas (multiplo
// de 8) desde la 22 y la 285, y aqui hay 242; las de los bordes, como su vecina
int firstLine(const CodedField &f) {
    const Fields &all = f.ntsc ? kNtsc : kPal;
    return f.second ? all.first2 : all.first1;
}
int fieldRow(const CodedField &f, int line) {
    const int row0 = f.ntsc ? (f.second ? 285 : 22) : firstLine(f);
    return std::clamp(line - row0, 0, f.height - 1);
}

// Las columnas con imagen de un campo en color: 0,1 us por pixel, y una linea activa dura 52 us (PAL) o 52,6 (NTSC)
int activePx(const CodedField &f) { return std::min(f.width, f.ntsc ? 526 : 520); }

// Las filas de un campo, en las suyas de la imagen (offset 0: las pares; 1: las impares)
void putRows(Image &g, const CodedField &f, const std::vector<uint8_t> &rgb, int offset) {
    const int left = (f.width - g.width) / 2;
    for (int row = offset; row < g.height; row += 2) {
        const auto src = rgb.begin() + (ptrdiff_t(fieldRow(f, firstLine(f) + row / 2)) * f.width + left) * 3;
        std::copy_n(src, g.width * 3, g.rgb.begin() + ptrdiff_t(row) * g.width * 3);
    }
}

}  // namespace

bool H264Gate::pass(const CodedField &f) {
    if (f.seq != next_) ready_[0] = ready_[1] = false;
    next_ = f.seq + 1;
    bool &ready = ready_[f.second];
    ready = ready || f.key;
    return ready;
}

std::vector<uint8_t> nv12ToRgb(const std::vector<uint8_t> &nv12, int width, int height) {
    const size_t w = size_t(width), h = size_t(height);
    if (width <= 0 || height <= 0 || width % 2 || height % 2 || nv12.size() != w * h * 3 / 2) return {};
    std::vector<uint8_t> rgb(w * h * 3);
    const auto level = [](float v) { return uint8_t(std::clamp(v + 0.5f, 0.0f, 255.0f)); };
    uint8_t *to = rgb.data();
    for (size_t y = 0; y < h; ++y) {
        const uint8_t *luma = nv12.data() + y * w, *uv = nv12.data() + (h + y / 2) * w;
        for (size_t x = 0; x < w; ++x, to += 3) {
            const float l = luma[x], u = float(uv[x & ~size_t(1)]) - 128, v = float(uv[x | 1]) - 128;
            to[0] = level(l + 1.402f * v);
            to[1] = level(l - 0.344f * u - 0.714f * v);
            to[2] = level(l + 1.772f * u);
        }
    }
    return rgb;
}

std::optional<Image> FieldPair::add(const CodedField &f, std::vector<uint8_t> rgb) {
    if (f.width <= 0 || f.height <= 0 || rgb.size() != size_t(f.width) * f.height * 3) return std::nullopt;
    const bool waiting = !rgb_.empty(), pair = f.second && f.ntsc == head_.ntsc && f.width == head_.width;
    std::optional<Image> out;
    if (waiting && (pair || !f.second)) {
        out = Image{activePx(head_), (head_.ntsc ? kNtsc : kPal).rows, {}, {}};
        out->rgb.resize(size_t(out->width) * out->height * 3);
        putRows(*out, head_, rgb_, 0);
        if (pair) putRows(*out, f, rgb, 1);
        else putRows(*out, head_, rgb_, 1);
    }
    rgb_.clear();
    if (!f.second) head_ = f, rgb_ = std::move(rgb);
    return out;
}

std::vector<VideoLine> fieldLines(const CodedField &f, const std::vector<uint8_t> &levels) {
    std::vector<VideoLine> out;
    if (f.width <= 0 || f.height <= 0 || levels.size() != size_t(f.width) * f.height) return out;
    const int first = firstLine(f);
    for (int line = first; line < first + (f.ntsc ? kNtsc : kPal).rows / 2; ++line) {
        const auto src = levels.begin() + ptrdiff_t(fieldRow(f, line)) * f.width;
        VideoLine l{line, f.ntsc ? kLineNtsc : uint8_t(0), {src, src + f.width}};
        // el puente ya deshizo la vuelta del blanco: un nivel bajo es negro que el JPEG hundio (luma)
        for (uint8_t &v : l.px) v = std::max(v, uint8_t(kWrapped));
        out.push_back(std::move(l));
    }
    return out;
}

void Picture::start(int width, bool ntsc) {
    ntsc_ = ntsc;
    cur_ = Image{width, (ntsc ? kNtsc : kPal).rows, {}, {}};
    cur_.px.assign(size_t(cur_.width) * cur_.height, 0);
    written_.assign(size_t(cur_.height), false);
    uv_.assign(size_t(cur_.height), {});
    fresh_.assign(size_t(cur_.height), false);
    prev_.clear();
    any_ = false;
}

void Picture::addColor(const ColorLine &c) {
    if (c.line <= 0 || (c.flags & kColorWeak) || c.uv.empty() || bool(c.flags & kLineNtsc) != ntsc_) return;
    const int row = rowOf(c.line, ntsc_ ? kNtsc : kPal);
    if (row < 0 || row >= int(uv_.size())) return;
    const float gain = float(kBurstNominal) / float(std::max(c.burst, kBurstMin));
    auto &uv = uv_[size_t(row)];
    if (uv.size() != c.uv.size()) uv.clear();  // otro numero de U/V: se empieza de nuevo
    const bool fresh = uv.empty();
    uv.resize(c.uv.size());
    for (size_t j = 0; j < c.uv.size(); ++j)
        uv[j] = fresh ? gain * c.uv[j] : (1 - kColorNew) * uv[j] + kColorNew * gain * c.uv[j];
    colorFor_ = kColorHold;
}

// La imagen que se acaba: las filas que nunca llegaron, como la de encima (o la de debajo); con color, pintada
Image Picture::finish() {
    Image g = cur_;
    for (int r = 0; r < g.height; ++r)
        if (!written_[size_t(r)]) {
            const int from = r > 0 ? r - 1 : 1;
            const auto src = g.px.begin() + ptrdiff_t(from) * g.width;
            std::copy_n(src, g.width, g.px.begin() + ptrdiff_t(r) * g.width);
        }
    if (prev_.size() == g.px.size()) settle(g);
    prev_ = g.px;
    fresh_.assign(fresh_.size(), false);
    if (colorFor_ > 0) {
        colorFor_--;
        paint(g);
    }
    return g;
}

namespace {

// El color de cada fila: el suyo o, sin el, entre los de encima y debajo (antes de la primera o tras la ultima, como
// ella), suavizado en vertical. n valores U/V por fila; filas sin n valores: sin color propio
std::vector<float> rowColors(const std::vector<std::vector<float>> &uv, size_t n) {
    const int h = int(uv.size());
    std::vector<float> rows(size_t(h) * n);
    int prev = -1;
    for (int r = 0; r <= h; ++r) {
        if (r < h && uv[size_t(r)].size() != n) continue;
        const int from = prev < 0 ? r : prev, to = r < h ? r : prev;
        for (int k = prev + 1; k < std::min(r + 1, h); ++k)
            for (size_t j = 0; j < n; ++j) {
                const float t = to == from ? 0.f : float(k - from) / float(to - from);
                rows[size_t(k) * n + j] = (1 - t) * uv[size_t(from)][j] + t * uv[size_t(to)][j];
            }
        prev = r;
    }
    std::vector<float> smooth(rows.size());
    for (int r = 0; r < h; ++r) {
        const int a = std::max(0, r - kColorRows / 2), b = std::min(h - 1, r + kColorRows / 2);
        for (size_t j = 0; j < n; ++j) {
            float sum = 0;
            for (int k = a; k <= b; ++k) sum += rows[size_t(k) * n + j];
            smooth[size_t(r) * n + j] = sum / float(b - a + 1);
        }
    }
    return smooth;
}

// Una fila a R G B: sus U/V (seg pares) estirados a lo ancho y con el brillo (Y'UV, como en el PAL:
// B = Y + U/0,493, R = Y + V/0,877)
void rgbRow(const uint8_t *y, const float *uv, int seg, int width, uint8_t *out) {
    for (int x = 0; x < width; ++x) {
        const float pos = std::clamp((x + 0.5f) * seg / width - 0.5f, 0.f, float(seg - 1));
        const int i = std::min(int(pos), std::max(seg - 2, 0)), i2 = std::min(i + 1, seg - 1);
        const float t = pos - float(i);
        const float u = ((1 - t) * uv[2 * i] + t * uv[2 * i2]) / (kWhite - kBlank);
        const float v = ((1 - t) * uv[2 * i + 1] + t * uv[2 * i2 + 1]) / (kWhite - kBlank);
        const float luma = y[x] / 255.f;
        const float red = luma + v / 0.877f, blue = luma + u / 0.493f;
        const float green = (luma - 0.299f * red - 0.114f * blue) / 0.587f;
        for (const float ch : {red, green, blue}) *out++ = uint8_t(std::clamp(ch * 255.f + 0.5f, 0.f, 255.f));
    }
}

}  // namespace

namespace {

// 1 si un cambio de d (0-255) es ruido, 0 si es movimiento, y entre medias
float stillness(int d) { return std::clamp(float(kMoving - d) / float(kMoving - kStill), 0.f, 1.f); }

// la fila que llego mas cerca de r, hacia arriba (step -1) o abajo (+1); -1 si no hay en kReach filas
int nearestFresh(const std::vector<bool> &fresh, int r, int step) {
    for (int k = 1; k <= kReach; ++k) {
        const int i = r + step * k;
        if (i >= 0 && i < int(fresh.size()) && fresh[size_t(i)]) return i;
    }
    return -1;
}

}  // namespace

void Picture::settle(Image &img) const {
    const int w = img.width;
    const auto at = [w](const std::vector<uint8_t> &v, int r, int x) { return int(v[size_t(r) * w + x]); };
    std::vector<uint8_t> out = img.px;
    for (int r = 0; r < img.height; ++r) {  // las que llegaron: el ruido, promediado con la anterior si esta quieta
        if (!fresh_[size_t(r)]) continue;
        for (int x = 0; x < w; ++x) {
            const int now = at(img.px, r, x), before = at(prev_, r, x);
            const float keep = 0.5f * stillness(std::abs(now - before));
            out[size_t(r) * w + x] = uint8_t(std::lround(now + keep * float(before - now)));
        }
    }
    for (int r = 0; r < img.height; ++r) {  // las que no llegaron: como estaban o, si se mueve, de sus vecinas
        if (fresh_[size_t(r)] || !written_[size_t(r)]) continue;
        const int up = nearestFresh(fresh_, r, -1), down = nearestFresh(fresh_, r, 1);
        if (up < 0 && down < 0) {
            std::copy_n(prev_.begin() + ptrdiff_t(r) * w, w, out.begin() + ptrdiff_t(r) * w);
            continue;
        }
        const int a = up < 0 ? down : up, b = down < 0 ? up : down;
        const float t = a == b ? 0.f : float(r - a) / float(b - a);
        for (int x = 0; x < w; ++x) {
            const int moved =
                (std::abs(at(img.px, a, x) - at(prev_, a, x)) + std::abs(at(img.px, b, x) - at(prev_, b, x))) / 2;
            const float between = (1 - t) * float(at(out, a, x)) + t * float(at(out, b, x));
            const float s = stillness(moved);
            out[size_t(r) * w + x] = uint8_t(std::lround(s * float(at(prev_, r, x)) + (1 - s) * between));
        }
    }
    img.px = std::move(out);
}

void Picture::paint(Image &img) const {
    size_t n = 0;  // valores U/V por fila (2 x cseg): los de la ultima fila con color
    for (const auto &uv : uv_)
        if (!uv.empty()) n = uv.size();
    if (n < 2) return;
    const std::vector<float> rows = rowColors(uv_, n);
    img.rgb.resize(size_t(img.width) * img.height * 3);
    for (int r = 0; r < img.height; ++r)
        rgbRow(&img.px[size_t(r) * img.width], &rows[size_t(r) * n], int(n / 2), img.width,
               &img.rgb[size_t(r) * img.width * 3]);
}

std::vector<Image> Picture::add(const VideoFrame &frame) {
    std::vector<Image> out;
    for (const VideoLine &l : frame.lines) {
        if (l.line <= 0 || l.px.empty()) continue;
        const bool ntsc = l.flags & kLineNtsc;
        if (ntsc != ntsc_ || int(l.px.size()) != cur_.width) start(int(l.px.size()), ntsc);
        if (l.line < last_ && any_) out.push_back(finish());  // la numeracion vuelve a empezar: imagen completa
        last_ = l.line;
        const int row = rowOf(l.line, ntsc ? kNtsc : kPal);
        if (row < 0) continue;
        std::transform(l.px.begin(), l.px.end(), cur_.px.begin() + ptrdiff_t(row) * cur_.width, luma);
        written_[size_t(row)] = fresh_[size_t(row)] = any_ = true;
    }
    for (const ColorLine &c : frame.color) addColor(c);
    return out;
}

}  // namespace c5
