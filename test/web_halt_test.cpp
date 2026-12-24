// Parar el programa del chip (wifi-sdr Cpu8822b::halt) y devolver los registros (La8822b::restore), con un 8822B falso
// que hace lo que el de verdad: mientras su CPU funciona, ejecuta las escrituras con el dato de la ultima lectura
// (medido por wifi-sdr: 4 de cada 5; aqui, todas). Visto con el adaptador en Chrome en Windows (2026-12-24): la CPU
// seguia en marcha, el registro 0x808 quedaba en 0000ff33 y el ADC dejaba de escribir.
#include <libusb.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "cpu88xx.h"
#include "la88xx.h"
#include "rtlreg.h"

// de devourer; aqui no se carga ningun programa
unsigned char array_mp_8822b_fw_nic[64] = {};
unsigned int array_mp_8822b_fw_nic_len = sizeof array_mp_8822b_fw_nic;

namespace {
constexpr int kRunning = 0x04;  // registro 3: la CPU en marcha

struct FakeChip {
  std::vector<uint8_t> reg = std::vector<uint8_t>(0x10000);
  uint8_t last_in[4] = {};
  bool stuck = false;  // la CPU no se para con nada

  bool running() const { return reg[3] & kRunning; }
  int control(uint8_t type, uint16_t addr, unsigned char *data, uint16_t len) {
    if (type == 0xC0) {
      std::memcpy(data, &reg[addr], len);
      for (int i = 0; i < 4; i++) last_in[i] = data[i % len];
      return len;
    }
    const bool was = running();
    for (int i = 0; i < len; i++) reg[addr + i] = was ? last_in[i % 4] : data[i];
    if (was && stuck) reg[3] |= kRunning;
    return len;
  }
  uint32_t r32(uint16_t a) const {
    uint32_t v;
    std::memcpy(&v, &reg[a], 4);
    return v;
  }
  void w32(uint16_t a, uint32_t v) { std::memcpy(&reg[a], &v, 4); }
};
FakeChip g_chip;

bool g_failed = false;
void check(const char *what, bool ok) {
  if (!ok) g_failed = true;
  std::printf("%-76s %s\n", what, ok ? "ok" : "FALLO");
}

// Un chip con el flujo en marcha: registros como los del adaptador y, en la ventana, la tabla que deja start()
void streaming(bool table) {
  g_chip = {};
  g_chip.w32(0x0100, 0x06ff);
  g_chip.w32(0x0808, 0x3e028233);
  g_chip.w32(0x0C50, 0x40);
  g_chip.reg[0x1D] = 0x01;
  g_chip.reg[3] = 0xD8;
  if (table)
    for (int i = 0; i < 256; i++) g_chip.reg[0x8800 + i] = static_cast<uint8_t>(i);
}
}  // namespace

extern "C" int LIBUSB_CALL libusb_control_transfer(libusb_device_handle *, uint8_t type, uint8_t, uint16_t value,
                                                  uint16_t, unsigned char *data, uint16_t len, unsigned) {
  return g_chip.control(type, value, data, len);
}
extern "C" const char *LIBUSB_CALL libusb_error_name(int) { return "?"; }

int main() {
  wsdr::Reg reg(nullptr, true);
  wsdr::Cpu8822b cpu(reg);
  {
    streaming(true);
    wsdr::La8822b la(reg);
    la.snapshot();
    g_chip.w32(0x0808, 0x2e028233);  // lo que cambia configure()
    g_chip.reg[3] |= kRunning;
    cpu.halt();
    check("con el flujo en marcha, la CPU se para", !g_chip.running());
    check("y el resto de ese registro no cambia", g_chip.reg[3] == 0xD8);
    la.restore();
    check("los registros vuelven a lo que habia (0x808: OFDM encendido)", g_chip.r32(0x0808) == 0x3e028233);
    check("y REG_CR", (g_chip.r32(0x0100) & 0xffff) == 0x06ff);
  }
  {
    streaming(true);
    cpu.halt();
    check("con la CPU ya parada no cambia nada", g_chip.reg[3] == 0xD8 && g_chip.reg[0x1D] == 0);
  }
  {
    streaming(false);  // la ventana esta en otra pagina: lo que se lee ahi no se puede escribir en el registro 3
    g_chip.reg[3] |= kRunning;
    bool threw = false;
    try {
      cpu.halt();
    } catch (const std::runtime_error &) {
      threw = true;
    }
    check("sin la tabla no escribe basura, y avisa de que no se para", threw && g_chip.reg[3] == (0xD8 | kRunning));
  }
  {
    streaming(true);
    g_chip.reg[3] |= kRunning;
    g_chip.stuck = true;
    bool threw = false;
    try {
      cpu.halt();
    } catch (const std::runtime_error &) {
      threw = true;
    }
    check("si no se para, lo dice", threw);
  }
  return g_failed ? 1 : 0;
}
