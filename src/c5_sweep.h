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

}  // namespace c5
