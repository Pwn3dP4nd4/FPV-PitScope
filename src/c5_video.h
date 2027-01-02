// Video FM de un ESP32-C5 con el firmware ESPsoup (pit711/espsoup-firmware, docs/espsoup-c5.md, orden VFM): el C5
// demodula el video en el chip y manda sus lineas ya muestreadas (por su USB, ~0,94 MB/s, no caben las muestras de
// radio). Aqui, la orden, la lectura de lo que llega y el montaje de las imagenes. Sin Qt: el puerto lo abre quien
// lo use (C5Backend).
//
// Por el cable: "VFL <seq> <t_us> <nlines> <px> <gap_in> <crc32 hex> <tip_khz> <blank_khz> <st>\n" y nlines x
// (8 + px) bytes con su CRC32 (zlib). Cada linea: u16 numero ITU (PAL 1-625, NTSC 1-525; 0 = sin sincronismo
// vertical), u8 flags (32 = NTSC), u8 campo, u32 t16, y px niveles (0 sincronismo, 64 negro, 213 blanco).
// Con color (ESPsoup 0.7.1, VFMCOLOR), ademas: "VFC <seq> <t_us> <n> <2 + 2*cseg> <every> <crc32 hex> <step>\n" y
// n x (10 + 2*cseg) bytes: u16 linea, u8 flags (4 = rafaga debil, 32 = NTSC), u8 amplitud de la rafaga, u32 t16, u8
// fase de la rafaga, u8 fase de referencia y cseg pares (i8 U, i8 V) en pasos de luma (149 = blanco), ya girados con
// la rafaga. El C5 calcula el color de una linea de cada ~16-29 (rotando: en ~1 s todas las filas tienen el suyo).
// Comprimidas (firmware pitscope-c5, VFMZ: orden "VFMZ 1"), en lugar de VFL: "VFZ <seq> <t_us> <nlines> <px> <gap_in>
// <sum hex> <tip_khz> <blank_khz> <st> <bytes>\n" y bytes. Cada linea: u16 numero, u8 flags, u8 campo, u16 t16, u8 len
// y len bytes: u8 q, u8 k y los px niveles, cada uno predicho del anterior en pasos de q con un codigo Rice de k bits
// (docs/espsoup-c5.md del firmware). sum: una suma de palabras de 32 bits, no el CRC32 (al C5 le cuesta menos).
// En JPEG (placa WTDKP4C5-S1: un ESP32-P4 entre el C5 y el USB, firmware p4/ de pitscope-c5), en lugar de VFL: "VFJ
// <seq> <t_us> <filas> <px> <filas que faltan> <crc32 hex> <calidad> <campo> <estado> <tip_khz> <blank_khz> <bytes>\n" y
// un JPEG gris con un campo entero (estado: 2 segundo campo, 4 NTSC). Solo llega enganchado.
// En color (la misma placa, ordenes P4RAW y VFMRAW: el C5 manda al P4 la fase de la senal y el P4 la decodifica), VFJ con
// 8 mas en el estado: un JPEG en color de 544 px, ya con el negro en 0 y el blanco en 255. Los campos, por parejas.
// En H.264 (puente 0.7.0, orden P4H264), VFH: como el VFJ en color, con el QP en lugar de la calidad y 16 mas en
// el estado si es una imagen entera. Los primeros campos son un flujo y los segundos otro, cada uno predicho del suyo.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace c5 {

// Pixeles por linea: con 48 llegan todas (15 625 lineas/s en PAL); con 128, el USB solo deja pasar ~6 250 y cada
// imagen sale al 73 % (medido por ESPsoup, docs/espsoup-c5.md)
constexpr int kVideoPx = 48;
// Con color, 40: el color se lleva 1/8 del ancho por el USB y con 48 no cabrian todas las lineas (ESPsoup mide con 40)
constexpr int kColorPx = 40;
constexpr int kColorSeg = 16;
// Nitido: 96 px por linea. Pasa la mitad de las lineas (medido con la placa y un VTX en R1: 7 060 por segundo con 96,
// 14 300 con 40); cada fila se renueva una imagen de cada dos (las demas siguen con la anterior), pero el OSD se lee.
// Con 128, el 37 % de las lineas y mas saltos al moverse, apenas mas nitido
constexpr int kSharpPx = 96;
// Con pitscope-c5 (VFMZ y VFMBS) el C5 da para mas (medido igual, NTSC con color): con 96 px llegan 13 800-13 900
// lineas/s, casi todas, y es el fluido; con 112, 11 400; con 128, 9 100 (la CPU del C5 descarta un tercio, el USB va
// sobrado) pero el OSD sale algo mas nitido, y es el nitido
constexpr int kFastSharpPx = 128, kFastSmoothPx = 96;
// El LO, por debajo de la portadora: una portadora justo en DC se suprime (docs/espsoup-c5.md)
constexpr int kVideoLoBelowMhz = 2;

// "VFM 2 2 48 0 0 1 900": 20 MS/s, PAL o NTSC solo, sin las lineas del borrado vertical, 900 kB/s por el USB. Con
// color, "... 16 0 2": 16 U/V por linea, cada cuantas lineas lo decide el C5 (segun su carga), fase cada 2 bytes.
// sharp: kSharpPx por linea; si no (fluido), todas las lineas (kVideoPx, o kColorPx con color). fast: el firmware
// tiene VFMZ y VFMBS (pitscope-c5): kFastSharpPx o kFastSmoothPx, con color o sin el
std::string videoCommand(bool color, bool sharp, bool fast = false);
// Antes del VFM, si el firmware lo tiene (CAPS VFMZ): las lineas comprimidas (VFZ). Se queda puesto en la placa hasta
// reiniciarla. Medido con la placa y un VTX NTSC en R1, nitido (96 px) y con color: sin comprimir, 7 170 lineas/s; con
// VFMZ y el discriminador de la CPU, igual (la CPU del C5 no da para mas: q 1 y el USB a medias); con VFMZ y el del
// BitScrambler (pitscope-c5, VFMBS), 13 800-13 900, q 6-7, casi todas seguidas: en nitido llegan tantas como en fluido
constexpr char kCompressedVideo[] = "VFMZ 1";
// Con el puente ESP32-P4 (P4? dice P4JPEG), en nitido: el C5 manda al P4 las lineas de 256 px sin comprimir y sin
// limite, y el P4 las comprime en JPEG. Medido con la placa y un VTX NTSC en R6, sin color: 59,7 campos/s con todas
// sus lineas, a 0,81 MB/s con 850. 800, para dejar sitio al color (~40 kB/s)
constexpr char kUncompressedVideo[] = "VFMZ 0";
constexpr char kBridgeJpeg[] = "P4JPEG 800";
std::string jpegVideoCommand(bool color);
// Detallada, si el C5 tiene VFMRAW y el puente P4RAW: el P4 decodifica en color, con calidad 60 o mas; lo que no cabe a
// 850 kB/s se quita en campos. Medido con la placa y un VTX NTSC en R6 (puente 0.8): 35-38 campos/s (17-19 imagenes),
// con todas las lineas, a 0,94 MB/s. 102: donde toma el JPEG del P4 el Y, el U y el V (medido con barras de color)
constexpr char kBridgeColor[] = "P4RAW 850 60 102", kBridgeColorOff[] = "P4RAW 0 0", kRawVideo[] = "VFMRAW";
// Lo mismo en H.264, si el puente tiene P4H264 y aqui hay con que descomprimirlo (H264Decoder): la mitad de datos.
// Medido igual: 59,7 campos/s (30 imagenes) con todas las lineas, a 0,42 MB/s (38 con el
// puente 0.7), y el JPEG de esos datos sale a bloques. 40: el QP que no pasa
constexpr char kBridgeH264[] = "P4H264 400 40 102";
// "FREQ 5656" para ver la portadora de 5658 MHz: el LO, en los MHz enteros del canal menos kVideoLoBelowMhz
int videoLoMhz(double carrierMhz);
std::string tuneCommand(double carrierMhz);
// Cuanto esta el VTX por encima del canal visto (MHz), con los niveles de una trama (tip y blank, kHz respecto al LO y
// con su signo): el centro de la excursion, a 1,75 profundidades de sincronismo sobre el (como el off_mhz del
// RTL8812BU, kSwingMiddle en src/radio/radio.cpp). Con cualquier polaridad si el C5 ve los dos niveles; si uno cae
// fuera de lo que mide (el VTX a mas de ~3 MHz), con el otro y una profundidad tipica (sincronismo abajo)
double carrierOffsetMhz(int tipKhz, int blankKhz, double carrierMhz);

// bits de st en cada trama
constexpr unsigned kVideoLocked = 1, kVideoVLocked = 2, kVideoNtsc = 4;
constexpr uint8_t kLineNtsc = 32;  // flags de una linea

struct VideoLine {
    int line = 0;  // ITU; 0 = sin sincronismo vertical
    uint8_t flags = 0;
    std::vector<uint8_t> px;
};
constexpr uint8_t kColorWeak = 4;  // flags de una linea de color: sin rafaga (camara en blanco y negro)
struct ColorLine {
    int line = 0;  // ITU; 0 = sin sincronismo vertical
    uint8_t flags = 0;
    int burst = 0;           // amplitud de la rafaga, en pasos de luma (la nominal, 0,15 V: ~32)
    std::vector<int8_t> uv;  // U, V, U, V... (cseg pares)
};
struct CodedField {
    int width = 0, height = 0;
    bool second = false, ntsc = false, colour = false;
    std::vector<uint8_t> data;  // en JPEG o en H.264
    bool h264 = false, key = false;  // key: una imagen entera, que no se predice de otra
    unsigned seq = 0;
};
// Que campos en H.264 se pueden descomprimir. Uno se predice del anterior de su flujo: si se pierde alguno, los dos
// flujos esperan a su siguiente imagen entera (hay una cada 15; el puente, si no pudo mandar uno, empieza por ella)
class H264Gate {
public:
    bool pass(const CodedField &f);

private:
    unsigned next_ = 0;
    bool ready_[2] = {};
};
// NV12 (el Y y, a la mitad, los U V) a R G B, con el negro en 0 y el blanco en 255 (BT.601): lo que manda el puente
std::vector<uint8_t> nv12ToRgb(const std::vector<uint8_t> &nv12, int width, int height);
// Las lineas de un campo ya descomprimido (width x height niveles, como los de VFL), con su numero
std::vector<VideoLine> fieldLines(const CodedField &f, const std::vector<uint8_t> &levels);
struct Image;
// Entrelaza los campos en color del puente, ya descomprimidos (R G B, width x height x 3), sin los margenes negros de los
// lados. La imagen sale con el segundo campo; si otro primero llega antes (una camara que no entrelaza), la de ese campo
// solo, con cada fila repetida
class FieldPair {
public:
    std::optional<Image> add(const CodedField &f, std::vector<uint8_t> rgb);

private:
    CodedField head_;  // el primer campo, esperando al segundo (rgb_ vacio: ninguno)
    std::vector<uint8_t> rgb_;
};
struct VideoFrame {
    unsigned st = 0;
    int tipKhz = 0, blankKhz = 0;  // los niveles del sincronismo y del negro (VFL/VFZ; en VFC, los de la anterior)
    std::vector<VideoLine> lines;
    std::vector<ColorLine> color;  // una trama VFC: solo color, sin lineas
    CodedField field;               // una trama VFJ o VFH: un campo sin descomprimir, sin lineas (vacio: otra)
};

// Lee lo que llega del puerto, a trozos de cualquier tamano. Lo que no es VFL se salta; con el CRC mal, se tira.
class VideoReader {
public:
    std::vector<VideoFrame> feed(const char *data, size_t n);  // las tramas completas con estos bytes
    int badFrames() const { return bad_; }
    const std::string &error() const { return error_; }  // el ultimo "ERR ..." (sin "ERR ")

private:
    void line(const std::string &l);
    void codedHeader(const std::string &l);
    std::string buf_;
    std::vector<VideoFrame> done_;
    std::string error_;
    int bad_ = 0;
    // la cabecera leida, esperando sus datos (need_ bytes)
    enum class Kind { Luma, Color, Compressed, Field };  // VFL, VFC, VFZ, VFJ o VFH
    VideoFrame payload(const uint8_t *p) const;
    bool unpack(const uint8_t *p, VideoFrame &f) const;  // VFZ: false si algun registro esta roto
    CodedField field_;  // la cabecera de un VFJ o un VFH, sin sus datos
    bool wantPayload_ = false;
    Kind kind_ = Kind::Luma;
    size_t need_ = 0;
    size_t lines_ = 0, px_ = 0;  // px_: VFL/VFC, bytes de cada linea tras sus 8 primeros; VFZ, pixeles de cada linea
    uint32_t crc_ = 0;
    unsigned st_ = 0;
    int tip_ = 0, blank_ = 0;
};

// Una imagen, fila a fila, con los dos campos entrelazados: el brillo (0 negro, 255 blanco) y, si llega color, R G B
struct Image {
    int width = 0, height = 0;  // px x 576 (PAL) / 484 (NTSC)
    std::vector<uint8_t> px;
    std::vector<uint8_t> rgb;  // width x height x 3; vacio: sin color (en grises). FieldPair solo da este
};

// Monta las imagenes con las lineas que llegan: cada una en su fila por su numero. Una imagen se da al volver a
// empezar la numeracion; las filas que no llegaron siguen con lo de la imagen anterior (o, si nunca llegaron, como la
// de encima). Con la imagen anterior (settle): las filas que llegaron, sin el temblor del ruido donde la escena esta
// quieta; las que no (en nitido llega la mitad), como estaban si esta quieta o, si se mueve, de sus vecinas de esta.
// El color de cada fila es el ultimo que llego para ella (de esta imagen o de otra: el C5 manda el de unas
// pocas lineas por imagen); las filas sin el suyo, entre las de encima y debajo. Sin color reciente, en grises.
class Picture {
public:
    std::vector<Image> add(const VideoFrame &frame);  // las imagenes que se completaron

private:
    void start(int width, bool ntsc);
    void addColor(const ColorLine &c);
    Image finish();
    void paint(Image &img) const;
    void settle(Image &img) const;
    Image cur_;
    std::vector<std::vector<float>> uv_;  // por fila, su color (vacio: aun ninguno)
    int colorFor_ = 0;                     // imagenes que aun se pintan en color sin que llegue mas
    std::vector<bool> written_;
    std::vector<bool> fresh_;    // filas que llegaron en esta imagen
    std::vector<uint8_t> prev_;  // el brillo de la imagen anterior, como se dio (vacio: ninguna)
    bool ntsc_ = false;
    int last_ = 0;  // numero de la ultima linea
    bool any_ = false;  // alguna linea en esta imagen
};

}  // namespace c5
