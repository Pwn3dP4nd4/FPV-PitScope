// Senales digitales (HDZero y otras) en el escaneo. Propio de FPVDesktopWiFiReceiver: fpv::Radio (src/radio) lo
// llama desde el hilo DSP en cada paso del escaneo, con Radio::set_digital_scan(). No decodifica nada: solo dice que hay una senal digital, su centro y su ancho.
//
// Que se busca: un bloque ancho y plano en el espectro (OFDM: todas las subportadoras con la misma potencia,
// bordes casi verticales), continuo en el tiempo (HDZero emite sin parar; el WiFi va a rafagas), de 12 a 31 MHz. Un
// DJI va a rafagas con una trama propia (tdd_frame): con ella, de 7 a 41 MHz.
// El video analogico en FM no es plano (su espectro es el histograma de niveles de la imagen, con picos en el
// sincronismo y el nivel de negro) y ademas pasa antes por la comprobacion de sincronismo de kepyur.
//
// Cada paso del escaneo ve +-16.5 MHz y los pasos van cada 20 MHz: una senal de 27 MHz casi nunca cabe entera
// en uno. Si un paso la ve cortada por un borde y el paso anterior la vio cortada por el otro, se unen. Un DJI de
// 40 MHz (~36) puede llenar ademas el paso de en medio (gap_floor): se unen los tres, si todos tienen su trama.
#pragma once
#include <complex>
#include <cstddef>
#include <optional>
#include <vector>

namespace kpx {

using cf = std::complex<float>;

// Bloque ancho y plano en el espectro de un paso (frecuencias relativas al centro de ese paso).
struct WideRegion {
    double f0_hz = 0, f1_hz = 0;            // banda ocupada, a suelo + 6 dB
    bool clip_lo = false, clip_hi = false;  // llega al borde del margen util: la senal sigue mas alla
    float snr_db = 0;                       // nivel mediano del bloque sobre el suelo de ruido
    float flat = 0;                         // fraccion del bloque a menos de 3 dB de su nivel mediano
    float duty = 0;                         // fraccion de rodajas de ~0.1 ms en las que el bloque esta presente
    double frame_s = 0;                     // periodo de trama TDD (tdd_frame), 0 = sin huecos regulares
    bool valley = false;                    // un valle hondo dentro: dos senales vecinas con los flancos juntos
    double core0_hz = 0, core1_hz = 0;      // la banda ocupada sin los hombros
    bool alone = false;                     // sin otra cosa pegada (ni el borde del margen util): no es un trozo
};

// db: espectro en dB con fftshift (kp::Psd::db()), fs: muestreo, edge_hz: margen util (+-) alrededor del centro.
// gap_floor: el de abajo. Si lo hay, lo mas bajo que se ve es la propia senal, y se usa en lugar de ese.
std::vector<WideRegion> find_wide_regions(const std::vector<float> &db, double fs, double edge_hz,
                                          std::optional<float> gap_floor = std::nullopt);

// Suelo de ruido (dB, en la escala de db) medido en las pausas de una senal a rafagas que llena el paso (DJI de
// 40 MHz): no deja ruido a la vista en frecuencia, pero si en el tiempo. Solo si el espectro es casi igual de alto en
// todo el paso, lo mas bajo emite y calla con el resto y supera ese ruido en mas de 6 dB; si no, nullopt. Vale
// tambien con muestras a huecos.
std::optional<float> gap_floor(const std::vector<float> &db, const cf *x, size_t n, double fs, double edge_hz);

// Continuidad en el tiempo de la banda [f0, f1] (relativa al centro) en las muestras x.
float band_duty(const cf *x, size_t n, double fs, double f0_hz, double f1_hz);

// Tramas TDD en la banda [f0, f1]: un patron emitir/callar que se repite con un periodo fijo de 1 a 4 ms (los huecos
// son del enlace de subida de las gafas). DJI (grabado con un VTX real en R2, 20 MHz): trama de 2.5 ms; con video,
// ~1.73 ms emitiendo, hueco de ~0.25 ms, ~0.37 ms emitiendo y hueco de ~0.1 ms; sin enlace con las gafas, 0.41 ms,
// hueco de 0.08, 0.43 ms y hueco de 1.53 ms. HDZero emite sin parar y el WiFi va a rafagas sin ritmo.
// Devuelve el periodo en segundos, 0 si no hay.
double tdd_frame(const cf *x, size_t n, double fs, double f0_hz, double f1_hz);

enum class Kind { None, HDZero, HDZeroNarrow, DJI, Other };
// Que parece por ancho, frecuencia y trama: con trama TDD de 2.5 ms, DJI (de 10, 20 o 40 MHz: ocupa ~9, ~18 o ~36;
// la trama solo se ha medido a 20), aunque este en un canal de HDZero; sin
// trama, HDZero (27 MHz, "wide") o HDZero estrecho (17 MHz, 540p60) si esta centrado en un canal de HDZero; si no,
// "otra senal digital" (Walksnail...).
Kind classify(double centre_hz, double width_hz, double frame_s = 0);
const char *kind_code(Kind k);  // "hdzero" / "hdzero_narrow" / "dji" / "digital" (para status_json)
// Canales de HDZero (MHz): R1-R8, E1, F1, F2, F4 y banda baja L1-L8.
const std::vector<double> &hdzero_channels_mhz();

struct DigitalSignal {
    double centre_hz = 0, width_hz = 0;  // absolutos
    float snr_db = 0;
    Kind kind = Kind::None;
};

// Estado del escaneo: un analyse() y un step_done() por paso, en orden; reset() al empezar un escaneo o un analisis y
// next_sweep() entre los barridos de un analisis.
class DigitalScan {
public:
    void reset();
    void next_sweep();
    void analyse(const std::vector<float> &db, const cf *x, size_t n, double fs, double edge_hz);
    // Hay en el ultimo analyse() un bloque que podria ser una senal digital: su duty y su trama solo valen con
    // muestras seguidas (el survey las toma a huecos y repite el paso seguido si esto dice que si)
    // Un paso lleno (o casi) que no era un DJI (WiFi de 40-80 MHz con trafico) no se repite en cada barrido: tras
    // dos seguidos sin su trama, se deja kFullSkip barridos, salvo que otro bloque pueda ser una senal digital. Se
    // recuerda de un barrido a otro (reset() lo borra).
    bool wants_timing(double centre_hz);
    // Senales completas en este paso, o uniendo este paso con el anterior. centre_hz: centro real del paso.
    std::vector<DigitalSignal> step_done(double centre_hz);

private:
    struct Abs {
        double f0, f1;
        bool clip_lo, clip_hi;
        float snr, flat, duty;
        double frame_s;
        bool valley, alone;
        double core0, core1;
    };
    struct FullStep {  // un paso que se vio lleno (o casi) y se repitio
        double centre_hz;
        int rejected = 0;  // veces seguidas que no era un DJI
        int skip = 0;      // barridos que quedan sin repetirlo
    };
    FullStep &full_step(double centre_hz);
    void remember_full(double centre_hz);
    struct View {  // lo que se ve con un suelo de ruido, unido de un paso a otro por separado
        std::vector<WideRegion> cur;
        std::vector<Abs> prev;
    };
    std::vector<DigitalSignal> view_done(View &v, double centre_hz) const;
    void join_halves(std::vector<Abs> &now, const std::vector<Abs> &prev, double centre_hz,
                     std::vector<Abs> &whole) const;
    static std::vector<Abs> absolute(const std::vector<WideRegion> &cur, double centre_hz);
    static std::optional<DigitalSignal> accept(const Abs &a);
    // gap_floor no siempre distingue un paso que llena una sola senal de otro con varias, que saldrian en un bloque:
    // por eso lo que se ve con el suelo normal se sigue aparte
    View normal_, filled_;  // filled_: con gap_floor; los bloques de normal_ si en ese paso no lo hay
    std::vector<FullStep> fullSteps_;
    bool hasGapFloor_ = false;  // en el ultimo analyse()
    bool askedFull_ = false;  // wants_timing() pidio repetir este paso por estar lleno
    double prevCentre_ = 0, edge_ = 16.5e6;
    bool havePrev_ = false;
};

}  // namespace kpx
