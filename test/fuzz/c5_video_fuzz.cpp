// Fuzzing del video del ESP32-C5 (c5::VideoReader: tramas VFL, VFC y VFZ, con el codigo Rice de estas): lo que
// llega por el puerto, y el montaje de las imagenes con lo leido (c5::Picture). Las sumas no se comprueban aqui
// (c5::checksumOk). Semillas: c5_fuzz_seeds
#include "c5_video.h"
#include "fuzz_input.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    c5::VideoReader reader;
    c5::Picture picture;
    fuzz::inChunks(data, size, [&](const char *p, size_t n) {
        for (const c5::VideoFrame &frame : reader.feed(p, n)) (void)picture.add(frame);
    });
    return 0;
}
