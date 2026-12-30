// El plan del escaneo para una seleccion de canales (src/scan_plan.h): que pasos se hacen. Sin adaptador.
//   scan_plan_test        sale con 1 si algun caso falla
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "scan_plan.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// algun paso a menos de reach MHz de mhz
bool covered(const std::vector<double> &plan, double mhz, double reach) {
    for (double hz : plan)
        if (std::fabs(hz / 1e6 - mhz) <= reach) return true;
    return false;
}
}  // namespace

int main() {
    // analogico: un paso cubre las portadoras a +-10 MHz; F1 5740 y F2 5760, en uno
    check(scan_plan_for({5740, 5760}) == std::vector<double>{5750e6}, "analogico: F1 y F2 en un paso, en medio");
    check(scan_plan_for({}).empty(), "nada elegido: vacio (el plan completo de kepyur)");

    // HDZero (27 MHz) solo se ve entero con el paso centrado en su canal (+-16,5 MHz utiles, src/kp_ext/digital_scan.h)
    const std::vector<double> hdz = scan_plan_for({}, {5658, 5695});
    check(hdz == std::vector<double>({5658e6, 5695e6}), "HDZero R1 y R2: un paso en cada canal");
    const std::vector<double> mixed = scan_plan_for({5740}, {5760});
    check(covered(mixed, 5760, 0.5), "HDZero F2 con F1 analogico: F2 con su paso centrado");
    check(covered(mixed, 5740, 10), "HDZero F2 con F1 analogico: F1 cubierto");
    check(mixed.size() == 2, "HDZero F2 con F1 analogico: dos pasos (no caben en uno)");
    check(scan_plan_for({5658}, {5658}) == std::vector<double>{5658e6}, "R1 analogico y HDZero: un solo paso");
    check(scan_plan_for({5665}, {5658}) == std::vector<double>{5658e6}, "E3 analogico, cubierto por el de HDZero R1");
    const std::vector<double> low = scan_plan_for({}, {5362, 5658});
    check(low.size() == 2 && low.front() == 5658e6, "como upstream: la banda baja (L) al final");

    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo ok");
    return failures ? 1 : 0;
}
