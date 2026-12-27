// Fuzzing del barrido del ESP32-C5 (c5::SweepReader): lo que llega por el puerto, y lo que la app hace despues con
// cada barrido (stitch, surveySteps, c5::Survey y findVtx). Las sumas no se comprueban aqui (c5::checksumOk).
// Semillas: las capturas reales de test/data (scripts/fuzz.sh)
#include "c5_sweep.h"
#include "fuzz_input.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    c5::SweepReader reader;
    c5::Survey survey;
    survey.reset(fpv::SurveyGrid::kLo, 0, 2);
    double t = 0;
    fuzz::inChunks(data, size, [&](const char *p, size_t n) {
        for (const c5::Sweep &sweep : reader.feed(p, n)) {
            (void)c5::stitch(sweep);
            (void)c5::surveySteps(sweep, fpv::SurveyGrid::kLo);
            survey.add(sweep, t += 0.1);  // ~88,6 ms cada uno en la placa
            (void)c5::findVtx(survey.spectrum());
        }
    });
    return 0;
}
