#pragma once
// Receptor saturado durante el analisis de 5,8 GHz (SurveyData::floorDb y clippedMHz, de fpv::Radio::survey_health):
// - el suelo de toda la banda sube: algo satura el receptor aunque no emita en 5,8 GHz (una emisora ELRS o Crossfire
//   a 1 W al lado: docs/research/seleccion-canal-vtx/README.md, 2.3). Todos los canales se ven mas ruidosos y el
//   analizador no sabe de donde viene. Se compara con el suelo mas bajo de este analisis: el del chip cambia con la
//   frecuencia, pero la mediana de la banda, despacio.
// - un paso recorta el ADC: una senal muy fuerte cerca (un VTX pegado al adaptador); se mide con menos ganancia y
//   lo flojo de ahi puede no verse.
#include <algorithm>
#include <optional>

namespace saturation {

// Provisional, sin medir: cuanto tiene que subir el suelo para avisar. Sin una emisora cerca, la mediana de la banda
// se mueve mucho menos (el suelo de cada paso: media deslizante, fpv::SurveyGrid::kFloorWeight). Confirmar con el
// adaptador y una emisora a 1 W a medio metro.
constexpr double kFloorRiseDb = 6;

// El suelo de un analisis: lo mas bajo visto y lo de ahora. Se reinicia entero al empezar otro analisis.
class FloorWatch {
public:
    // floorDb: SurveyData::floorDb (0: no se sabe) con sweeps barridos completos. Antes del primero, la mediana es
    // de una parte de la banda y no vale de referencia
    void add(int sweeps, double floorDb) {
        if (sweeps < 1 || floorDb == 0) {
            now_.reset();
            return;
        }
        now_ = floorDb;
        lowest_ = lowest_ ? std::min(*lowest_, floorDb) : floorDb;
    }
    // cuanto ha subido sobre lo mas bajo del analisis, si llega a kFloorRiseDb
    std::optional<double> rise() const {
        if (!now_ || !lowest_ || *now_ - *lowest_ < kFloorRiseDb) return std::nullopt;
        return *now_ - *lowest_;
    }

private:
    std::optional<double> lowest_, now_;
};

}  // namespace saturation
