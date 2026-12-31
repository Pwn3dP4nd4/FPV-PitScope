// Semillas para c5_video_fuzz: unas tramas VFL, VFC, VFZ, VFJ y VFH bien hechas (test/c5_vfl.h), cada una en su fichero y
// con el byte del tamano de los trozos delante (fuzz::inChunks). Uso: c5_fuzz_seeds <carpeta>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "../c5_vfl.h"

namespace {

void write(const std::string &dir, const char *name, uint8_t chunk, const std::string &bytes) {
    std::ofstream(dir + "/" + name, std::ios::binary) << char(chunk) << bytes;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::fprintf(stderr, "uso: c5_fuzz_seeds <carpeta>\n");
        return 2;
    }
    const std::string dir = argv[1];
    const std::vector<uint8_t> ramp = [] {
        std::vector<uint8_t> px(vfl::kPx);
        for (size_t i = 0; i < px.size(); ++i) px[i] = uint8_t(40 + 3 * i);
        return px;
    }();
    write(dir, "vfl", 63, vfl::frame(1, {{23, 0, 64}, {24, 0, 213}, {0, 0, 0}}) + vfl::frame(2, {{1, 0, 100}}));
    write(dir, "vfl_ntsc", 7, vfl::frame(1, {{20, 32, 120}, {21, 32, 90}}, 7));
    write(dir, "vfc", 31, vfl::colorFrame(1, {{23, 0, 20, -10}, {24, 4, 0, 0}}) + vfl::frame(2, {{23, 0, 150}}));
    write(dir, "vfz", 63, vfl::zFrame(1, {{23, 0, ramp, 1, 0}, {24, 0, ramp, 3, 2}}) + vfl::frame(2, {{1, 0, 64}}));
    write(dir, "vfj-color", 63, vfl::jpegFrame(1, std::string(40, char(0x5a)), 240, 544, 14));
    write(dir, "vfh", 63, vfl::h264Frame(0, std::string(40, char(0x5a)), 240, 544, 28));
    write(dir, "vfj", 63, vfl::jpegFrame(1, std::string(40, char(0x5a)), 240, 256, 6) + vfl::frame(2, {{1, 0, 64}}));
    write(dir, "err", 255, std::string("ERR busy\n") + vfl::frame(1, {{23, 0, 64}}));
    return 0;
}
