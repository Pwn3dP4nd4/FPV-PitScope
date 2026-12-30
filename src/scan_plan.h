#pragma once
#include <vector>

// Plan de escaneo para una seleccion de canales (MHz): los centros de paso (Hz) para fpv::Radio::set_scan_plan().
// Cada paso de kepyur mira +-16.5 MHz a 40 MS/s y necesita el lomo entero de la portadora (hasta ~13 MHz de
// ancho), asi que un paso cubre las portadoras a +-10 MHz de su centro, como los pasos de 20 MHz de upstream.
// Vacio = todos los canales: se usa el plan completo de kepyur (que tambien cubre frecuencias no estandar).
// hdzeroMHz: canales donde buscar HDZero. Su senal de 27 MHz solo cabe entera en un paso centrado en su canal
// (+-13,5 de +-16,5 MHz utiles); los analogicos que ya caen a +-10 MHz de uno de esos pasos no piden otro.
std::vector<double> scan_plan_for(std::vector<double> channelsMHz, std::vector<double> hdzeroMHz = {});

// Analizador de canales: pasos que cubren sin huecos lo..hi MHz (cada paso ve +-16.5 MHz; van cada 30 MHz).
std::vector<double> survey_plan_for(double loMHz, double hiMHz);

// Analizador de 2,4 GHz (ELRS): pasos cada 20 MHz, con centros de 2422 a 2462 MHz, y los de los extremos miden hasta
// +-20 MHz de su centro (fpv::Radio::survey(lo, hi)): 2422/2442/2462 cubren 2402..2482 MHz. El limite es de este plan:
// wifi-sdr ya admite centros de 2412 a 2484 a 40 MHz de ancho, sin probar aqui con el adaptador.
std::vector<double> survey_plan_24(double loMHz, double hiMHz);

// Pasos del plan completo de kepyur (radio.cpp, scan_plan(): 5652..5940 y 5370..5630 cada 20 MHz).
int full_scan_steps();
