// Barrido de espectro de un ESP32-C5 con el firmware ESPsoup (pit711/espsoup-firmware, docs/espsoup-c5.md): la
// orden SWEEP, la lectura de lo que llega por el puerto serie y el cosido de sus pasos en un espectro en dB sobre el
// suelo de ruido. Sin Qt: el puerto lo abre quien lo use.
//
// Por el cable: "SWEEP f0 f1 paso rate nfft navg\n"; por cada paso, la linea "SWP <MHz> <nfft> <crc32 hex> <us>\n"
// y nfft int16 LE (0,01 dB, de -fs/2 a +fs/2), con su CRC32 (zlib); al final "END SWEEP <pasos> <us>\n". Un fallo:
// "ERR <motivo>\n".
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "radio/survey.h"  // fpv::SurveyStep: el analizador acumula los barridos del C5 como los del RTL8812BU

namespace c5 {

// De cada paso solo sirven unos +-12 MHz alrededor de su centro: fuera, el filtro analogico del C5 deja ~25 dB
// menos y una senal fuerte se cuela desde el paso vecino (medido: R1 a +17 MHz del paso de 5640 con 32 dB). Pasos
// de 20 MHz, y de cada uno se toman +-10.
constexpr double kStepMhz = 20;
constexpr int kRateIdx = 0;        // 80 MS/s
constexpr double kFsMhz = 80;
constexpr int kNfft = 256;         // 0,3125 MHz por punto
constexpr int kNavg = 8;           // medido: 17 pasos (5640..5960) en ~95 ms
constexpr int kMaxNfft = 1024;     // lo mas que manda el firmware (SPEC 64..1024)

// "SWEEP 5640 5960 20 0 256 8"
std::string sweepCommand(int loMhz, int hiMhz);

uint32_t crc32(const uint8_t *data, size_t n);  // el de zlib
// La suma de una trama (CRC32 o la de VFZ) contra la de su cabecera. Con el fuzzing (test/fuzz, que define
// FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION solo en sus objetivos) vale cualquiera: si no, el fuzzer nunca acertaria
// una suma y no pasaria de la cabecera a los datos rotos
inline bool checksumOk(uint32_t got, uint32_t want) {
#ifdef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
    (void)got, (void)want;
    return true;
#else
    return got == want;
#endif
}

// La respuesta a una orden de texto ("INFO" -> "C5SDR ...", "CAPS" -> "CAPS ...", "FWOPT?" -> "FWOPT ..."): la primera
// linea ya completa (con su \n) de buf cuya primera palabra es key, sin el \n; vacia si aun no ha llegado. Una
// respuesta puede llegar partida (medido: CAPS en dos lecturas): la mitad no vale.
std::string findReply(const std::string &buf, const std::string &key);

// Una linea desde la ultima de estas palabras que tenga ("SWP ", "VFL "...); entera si ninguna. Lo ultimo de otra
// orden (los datos de un barrido o del video, sin \n al final) llega pegado delante de la primera cabecera de la
// siguiente
std::string fromKey(const std::string &line, const std::vector<std::string> &keys);

struct Step {
    double centreMhz = 0;
    std::vector<float> db;  // nfft puntos, de -fs/2 a +fs/2 (dBFS del firmware)
};
struct Sweep {
    std::vector<Step> steps;  // solo los que llegaron bien
    int badSteps = 0;         // los que no (CRC)
};

// Lee lo que llega del puerto, a trozos de cualquier tamano. Lo que no cuadra (CRC, cabecera rota) se descarta aqui.
class SweepReader {
public:
    // los barridos que se completaron con estos bytes
    std::vector<Sweep> feed(const char *data, size_t n);
    // el ultimo "ERR ..." del C5 (sin "ERR "); vacio si no hubo
    const std::string &error() const { return error_; }

private:
    void line(const std::string &l);
    std::string buf_;
    Sweep cur_;
    std::vector<Sweep> done_;
    std::string error_;
    // la cabecera SWP leida, esperando sus datos
    bool wantPayload_ = false;
    double payloadMhz_ = 0;
    int payloadNfft_ = 0;
    uint32_t payloadCrc_ = 0;
};

struct Bin {
    double mhz = 0;
    float db = 0;  // sobre el suelo de ruido
};
// El espectro de un barrido: de cada paso, los puntos en [centro - kStepMhz/2, centro + kStepMhz/2). El suelo de cada
// punto es la mediana, entre todos los pasos, del punto en su misma posicion dentro del paso: la forma del filtro
// (sube ~4 dB hacia el centro) y la espuria del centro de cada paso se van; una senal, que solo esta en un paso,
// no. Medido con R1 encendido: el resto de la banda queda en 0 dB de mediana y ~3 dB de p95; R1, a +50 dB.
std::vector<Bin> stitch(const Sweep &sweep);

// Los pasos de un barrido como los mide el RTL8812BU (fpv::survey_measure), para fpv::SurveyGrid (que empieza en
// gridLoHz): los puntos de stitch, ya sobre el suelo (floor 1), cada uno en las dos casillas de 156,25 kHz que cubre.
// El C5 manda una media de kNavg FFT por paso, sin rodajas de 0,1 ms: media y pico son ese valor, y duty es 1 si
// pasa de fpv::SurveyGrid::kDutyOver (6 dB). Los pasos van en orden; despues, SurveyGrid::end_sweep.
std::vector<fpv::SurveyStep> surveySteps(const Sweep &sweep, double gridLoHz);

// Cuantos barridos del C5 hacen un barrido del analizador: los que duran lo que uno del RTL8812BU en esa banda
// (5,8 GHz ~3 s, src/channel_analyzer.h; 2,4 GHz ~0,5 s, src/radio_backend.cpp). Medido en el C5: ~5,55 ms por paso
// (16 pasos en 88,6 ms, 17 en 94,5). Con un barrido del analizador por cada uno del C5, la recomendacion y lo que se
// cuenta por barridos (race::kMinSweeps...) irian unas 30 veces mas deprisa. f0/f1: centros del primer y el ultimo
// paso.
int sweepsPerSurvey(int f0Mhz, int f1Mhz);

// Un VTX analogico visto en el espectro de c5::Survey. El C5 no comprueba el video (el RTL8812BU si: su sincronismo),
// asi que se reconoce por la forma: una portadora siempre encendida, del ancho de un canal analogico. Sin el, el
// analizador no sabe que hay un VTX y sus bandas laterales parecen WiFi (advisor::find_wifi descarta las de los
// pilotos conocidos).
// Del punto mas fuerte que queda: su canal es lo que esta a menos de kVtxSpanDb de el (y por encima de kVtxDb), con
// baches de hasta 1 MHz; es un VTX si algun punto de ese canal esta siempre encendido (kVtxDuty) y mide
// kVtxMinBw..kVtxMaxBw.
// Lo que caiga en el alcance de sus bandas laterales (advisor::sideband_reach) y sea kSidebandBelowDb mas flojo, no:
// la misma regla que el recomendador usa con el WiFi.
// Medido (capturas reales, 5 barridos): R1 a 45 dB, duty 1 en el centro; R1 a 54 dB (mas cerca), sus bandas
// laterales a 5 y 13 MHz con 20-35 dB de media y duty 0,6-1 (decidiendo los bordes por el duty salian como otros
// VTX, "E3" y "E4"); una portadora estrecha en 5762,4 MHz, 10,8 dB en un solo punto. No es del C5: con los pasos
// en otro sitio sigue en la misma frecuencia, y de un dia a otro se ha movido hasta 5765 (~430 ppm, mas de lo que
// deriva un cristal); otra igual en 5920. Es RF de verdad y cuenta en el analizador. Una portadora continua que no sea
// video, de ese ancho, tambien contaria; un VTX real 10 dB mas flojo pegado a otro, no.
// Medido con imagen (R1 a ~50 dB, 70 barridos): cada paso mira ~26 us (256 x 8 muestras a 80 MS/s) y la portadora
// FM salta de 5655,5 a 5659,6 MHz de un barrido a otro. Ningun punto esta siempre encendido (el mas fuerte, duty
// 0,80-0,96: por debajo de 0,9 no salia y sus bandas laterales parecian el WiFi 132), pero el mas encendido de su
// canal si (0,98-1). Y en los primeros barridos la media es tan picuda que su canal (20 dB) mide 1,9-2,8 MHz.
constexpr float kVtxDb = 10;                     // media sobre el suelo
constexpr float kVtxSpanDb = 20;                 // su canal: hasta 20 dB por debajo de su punto mas fuerte
constexpr float kVtxDuty = 0.9f;  // el punto mas encendido de su canal, por encima de 6 dB en casi todas las medidas
// MHz; una portadora estrecha (un punto, 0,3), HDZero (27) y WiFi (20) se quedan fuera
constexpr double kVtxMinBw = 1.5, kVtxMaxBw = 16;
struct Vtx {
    double mhz = 0;     // centro (por potencia)
    float snrDb = 0;    // la media mas alta, dB sobre el suelo
    double bwMhz = 0;   // ancho de su canal (hasta kVtxSpanDb por debajo)
    std::string name;   // canal estandar mas cercano ("R1", kp::nearest_channel); "" si ninguno
};
// bins: fpv::SurveyGrid::spectrum (ordenados por MHz)
std::vector<Vtx> findVtx(const std::vector<fpv::SurveyBin> &bins);

// La parte del tiempo ocupada (duty) del C5 a 2,4 GHz, en la escala del RTL8812BU (con la que se ajusto el analisis de
// ELRS, src/elrs_advisor.h). Cada medida del C5 es la media de unas pocas FFT de 3,2 us repartidas por el paso; la
// del RTL, rodajas seguidas de 0,1 ms. Una trama corta de WiFi enciende toda una rodaja del RTL y se diluye en la
// media del C5. Medido a la vez (60 s, mucha WiFi): el C5 ve la WiFi ocupada 2-3 veces menos, y un ELRS cerca 1-1,5
// veces; ni el suelo (mediana de mas barridos), ni el umbral (2-4 dB: el ruido de las zonas vacias pasa a ocupado), ni
// 1-32 FFT por paso lo igualan. Por 2,5 lo que pasa de su ruido (zonas vacias: 0,002-0,011): el C5 ya no ve limpio
// lo que el RTL ve ocupado, y el nivel de 40-59 de 78 canales coincide (sin: 27-41; el RTL consigo mismo un minuto
// despues: 52 con WiFi, 60-66 con ELRS). Con WiFi aun se queda corto, y falta medir una banda tranquila
constexpr float kC5NoiseDuty = 0.01f, kDutyToRtl = 2.5f;
float dutyLikeRtl(float duty);

// El analisis con los barridos del C5: todos entran en la media (fpv::SurveyGrid) segun llegan, pero el analizador
// ve un barrido cada sweepsPerSurvey (sweeps). La memoria va en segundos, como con el RTL8812BU (setMemory). Asi la
// grafica se refresca con cada barrido, la recomendacion y la cascada van al ritmo de siempre, y el duty (que
// fraccion de las medidas pasa de 6 dB) sale de todas las medidas. El pico de la ultima pasada (la cascada) es el
// de todo el barrido del analizador, no solo el del ultimo del C5.
class Survey {
public:
    // como fpv::SurveyGrid::reset (bins 0: la rejilla de 5,8 GHz); perSurvey: sweepsPerSurvey
    void reset(double loHz, int bins, int perSurvey);
    void setMemory(double seconds) { grid_.set_memory(seconds); }
    void add(const Sweep &sweep, double tS);  // tS: cuando se midio (fpv::SurveyGrid::merge)
    int sweeps() const;          // barridos del analizador completos
    double loHz() const { return grid_.lo_hz(); }
    std::vector<fpv::SurveyBin> spectrum() const;
    // Los VTX en el aire (findVtx, por MHz): los de la memoria y los de los ultimos kRecentS. Solo con la memoria, uno
    // que se enciende con el analisis en marcha tardaba en reconocerse el 90 % de ella (kVtxDuty): con 15 s, ~13 s
    // (medido), y mientras tanto parecia una red WiFi.
    std::vector<Vtx> vtx() const;
    static constexpr double kRecentS = 3;  // ~un barrido del analizador (34 del C5)

private:
    fpv::SurveyGrid grid_;
    fpv::SurveyGrid recent_;  // lo mismo, con kRecentS de memoria: solo para vtx()
    int perSurvey_ = 1;
    bool band24_ = false;  // 2,4 GHz: el duty, como el del RTL8812BU (dutyLikeRtl)
    // por casilla, lineal: el pico del barrido del analizador en curso y el del anterior
    std::vector<double> peak_, prevPeak_;
};

}  // namespace c5
