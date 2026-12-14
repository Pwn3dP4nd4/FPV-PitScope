// Lo comun a los objetivos de fuzzing (test/fuzz, scripts/fuzz.sh)
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace fuzz {

// Los bytes, a trozos como llegan del puerto serie (el lector tiene que cortar bien una cabecera o unos datos
// partidos): el primer byte decide el tamano de los trozos, 1..256
template <class Feed>
void inChunks(const uint8_t *data, size_t size, Feed feed) {
    if (size == 0) return;
    const size_t chunk = size_t(data[0]) + 1;
    for (size_t i = 1; i < size; i += chunk)
        feed(reinterpret_cast<const char *>(data + i), std::min(chunk, size - i));
}

}  // namespace fuzz
