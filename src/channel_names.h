#pragma once
// Nombre de canal de un piloto. Varias bandas tienen canales a 0-4 MHz unos de otros (R5 5806 / A4 5805 / B5 5809,
// R7 = F8 5880...) y la portadora medida se desvia 1-3 MHz (cristales del VTX y del adaptador, el centro de la FM se
// mueve con la imagen): con solo la frecuencia no se sabe cual es. Se muestran todos los posibles ("R5/A4/F4") y el
// usuario dice cual es el suyo (se recuerda en el .ini, para siempre, hasta que elija otro de esos).
#include <QString>
#include <QStringList>

#include "channel_advisor.h"  // advisor::kDriftMHz
#include "video_system.h"

struct Pilot;

namespace chnames {

// el orden de las bandas: como kepyur, Raceband primero (es con mucho la mas usada)
constexpr char kBandOrder[] = "RFABEL";
constexpr double kWindowMHz = 4;  // canales estandar a esta distancia de la portadora: todos posibles
// y el elegido por el usuario, hasta esto mas lejos: la portadora medida baila (un VTX en 5843 con B7 elegido, medido
// el 20/12/2026: 5842,6-5843,3) y en el borde de kWindowMHz el nombre cambiaba de un barrido a otro
constexpr double kChosenMarginMHz = 1;

struct Resolved {
    QString name;               // el que se usa (OSD, ficheros, analizador); vacio si no hay ninguno cerca
    QStringList alternatives;   // todos los posibles, primero el elegido; vacia si solo hay uno
    bool chosen = false;        // el usuario lo eligio entre las alternativas
    bool ambiguous() const { return alternatives.size() > 1 && !chosen; }
    QString label() const { return ambiguous() ? alternatives.join(QLatin1Char('/')) : name; }
};

// Analogico: los canales a kWindowMHz, Raceband primero (luego F, A, B, E, L) salvo que el usuario haya elegido
// uno de ellos. HDZero: solo los canales que usa (R, L, E1, F1, F2, F4), a 3 MHz; no hay dudas.
// Las demas digitales (DJI, Walksnail...), ninguno: los suyos son otros, varios a 1-5 MHz de uno de HDZero o analogico
// (DJI 5705, 5768.5, 5804.5), y cambian con el modelo y la region. Se muestran sus MHz.
Resolved resolve(double mhz, VideoSystem system = VideoSystem::Analog);
// Pone name/altNames/nameChosen del piloto segun resolve()
void apply(Pilot &p);
// Lo que apply() dejo en el piloto (ambiguous(), label(): "R5/A4" mientras no se elija cual es)
Resolved resolved(const Pilot &p);
// El usuario dice que su canal es este: se prefiere a los otros posibles cerca de el (y se olvida otra eleccion
// entre ellos). Nombre de kp::fpv_channels() ("F4"); uno que no exista se ignora.
void choose(const QString &name);
// Frecuencia nominal de un canal estandar, 0 si no existe
double channelMHz(const QString &name);
// Cuanto se aparta un VTX analogico de su canal: del elegido por el usuario o, sin eleccion, del estandar mas
// cercano. Mas de advisor::kDriftMHz: un canal vecino o un VTX que se desvia al calentarse
struct Drift {
    QString channel;  // vacio: no es analogico
    double mhz = 0;   // lo medido menos el canal
};
Drift drift(const Pilot &p);
inline bool maybeHot(const Drift &d) {
    return !d.channel.isEmpty() && (d.mhz > advisor::kDriftMHz || d.mhz < -advisor::kDriftMHz);
}
// Donde ver un piloto HDZero (fpv::VideoKind::Hdzero), ancho o estrecho: la frecuencia de su canal, que el
// decodificador necesita a 1-2 MHz (la medida se desvia). 0 si no se puede: otra digital, o sin canal de HDZero
double hdzeroWatchMHz(const Pilot &p);
// Los canales que usa HDZero ("R1"): R1-R8, L1-L8, E1, F1, F2 y F4
bool hdzeroChannel(const QString &name);
// Un HDZero en esa frecuencia, sin escanear (el canal manual de Video): como si el escaneo lo hubiera encontrado
Pilot hdzeroPilot(double mhz);

}  // namespace chnames
