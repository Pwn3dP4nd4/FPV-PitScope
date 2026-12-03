// La ganancia de HDZero (fpv::HdzGain, src/radio/hdz_gain.h): sigue el nivel de las muestras sin perseguir bajadas
// cortas. Sin adaptador: el nivel de cada ventana de 100 ms se le da a mano o con un VTX de mentira (nivel segun la
// ganancia, ~1 dB por dB, medido el 2026-12-02 en la toma D de docs/research/prueba-hdzero).
//   hdz_gain_test        todos los casos; sale con 1 si alguno falla
#include <cmath>
#include <cstdio>
#include <string>

#include "hdz_gain.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
  std::printf("%-76s %s\n", what.c_str(), ok ? "ok" : "FALLO");
  if (!ok) failures++;
}

constexpr double kMax = 49.4;  // la ganancia maxima del 8812BU

// un VTX fijo: a 22 dB da `at22` de nivel (unidades del ADC); `fade` dB de mas o de menos en esa ventana
double level(double gain_db, double at22, double fade = 0) {
  return at22 * std::pow(10, (gain_db - 22 + fade) / 20);
}

// la ganancia ya asentada en el margen: arranca a 12 dB con un VTX que a 22 dB da 125
fpv::HdzGain settled() {
  fpv::HdzGain g(12, kMax);
  for (int i = 0; i < 20; i++) g.update(level(g.gain(), 125));
  return g;
}
}  // namespace

int main() {
  {
    fpv::HdzGain g(12, kMax);
    check(g.gain() == 12, "empieza con la ganancia dada");
    check(g.update(49) == 18, "al arrancar, una ventana floja basta para subir (hasta 6 dB)");
    check(g.update(30) == 18, "la ventana siguiente al cambio no cuenta (es la de la transicion)");
    check(g.update(75) == 24, "y sigue subiendo mientras no llegue al margen");
  }
  {
    fpv::HdzGain g = settled();
    const double before = g.gain();
    check(level(before, 125) >= fpv::HdzGain::kLow && level(before, 125) <= fpv::HdzGain::kHigh,
          "un VTX fijo: la ganancia acaba con el nivel dentro del margen");
    check(g.update(level(before, 125, -7)) == before, "ya asentada, una bajada de una ventana no cambia nada");
    check(g.update(level(before, 125, -7)) == before, "ni dos seguidas");
    check(g.update(level(before, 125, -7)) > before, "con tres seguidas fuera del margen, sube");
  }
  {
    fpv::HdzGain g = settled();
    const double before = g.gain();
    g.update(100);
    g.update(200);  // dentro: la cuenta vuelve a cero
    g.update(100);
    check(g.update(100) == before, "las ventanas fuera tienen que ser seguidas");
  }
  {
    fpv::HdzGain g = settled();
    const double before = g.gain();
    g.update(100);
    g.update(450);  // fuera por el otro lado
    g.update(100);
    check(g.update(100) == before, "y por el mismo lado");
  }
  {
    fpv::HdzGain g = settled();
    const double before = g.gain();
    g.update(450);
    g.update(450);
    check(g.update(450) == before + std::round(20 * std::log10(fpv::HdzGain::kTarget / 450.0)),
          "tres ventanas altas: baja hasta el objetivo");
  }
  {
    fpv::HdzGain g = settled();
    const double before = g.gain();
    check(g.update(900) == before + std::round(20 * std::log10(fpv::HdzGain::kTarget / 900.0)),
          "cerca de saturar, baja enseguida");
  }
  {
    fpv::HdzGain g = settled();
    const double before = g.gain();
    g.update(20);
    g.update(20);
    check(g.update(20) == before + fpv::HdzGain::kUp, "sube como mucho 6 dB de una vez");
  }
  {
    fpv::HdzGain g(45, kMax);
    for (int i = 0; i < 10; i++) g.update(10);
    check(g.gain() == kMax, "no pasa de la ganancia maxima");
    fpv::HdzGain h(3, kMax);
    for (int i = 0; i < 10; i++) h.update(2000);
    check(h.gain() == 0, "ni baja de 0 dB");
  }
  {
    // lo que se vio en C1 (2026-12-02): el nivel se mueve despacio (+-4 dB en 20 s) y cada ~2 s cae 7 dB durante
    // una ventana. kp::GainControl (150, 85-260, cada ventana) hizo 44 cambios en 60 s, casi todos en parejas (sube y
    // a los 200 ms baja); en esta simulacion hace 39. Aqui solo se corrige la deriva lenta.
    fpv::HdzGain g = settled();
    int changes = 0, last = -100, closest = 1000;
    for (int i = 0; i < 600; i++) {
      const double drift = 4 * std::sin(i * 2 * M_PI / 200);
      const double before = g.gain();
      g.update(level(g.gain(), 125, drift + (i % 20 == 7 ? -7 : 0)));
      if (g.gain() == before) continue;
      changes++;
      if (i - last < closest) closest = i - last;
      last = i;
    }
    std::printf("  (cambios en 60 s: %d; los mas cercanos, a %.1f s)\n", changes, closest / 10.0);
    check(changes <= 6, "un VTX que se mueve despacio y cae a ratos: pocos cambios en 60 s");
    check(closest >= 20, "y nunca dos en menos de 2 s (sin parejas de subir y bajar)");
  }

  std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
  return failures ? 1 : 0;
}
