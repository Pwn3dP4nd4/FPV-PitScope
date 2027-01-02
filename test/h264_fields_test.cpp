// H264Fields (src/h264_fields.h) con decodificadores falsos que contestan cuando quiere la prueba, como los del
// navegador: los campos salen en el orden en que llegaron, aunque un flujo vaya mas deprisa que el otro.
//   h264_fields_test       todos los casos; sale con 1 si alguno falla
#include <cstdio>
#include <deque>
#include <string>

#include "h264_fields.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-70s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// Lo que tienen a medias los dos flujos; una imagen es aqui el primer byte de su campo
struct Browser {
    std::deque<std::function<void()>> flow[2];
    int opened = 0;
    bool broken = false;  // contesta que no puede

    std::unique_ptr<H264Decoder> open() {
        struct Decoder : H264Decoder {
            std::deque<std::function<void()>> &work;
            const bool &broken;
            Decoder(std::deque<std::function<void()>> &w, const bool &b) : work(w), broken(b) {}
            ~Decoder() override { work.clear(); }  // cerrado: ya no avisa
            void decode(const std::vector<uint8_t> &data, Done done) override {
                work.push_back([this, data, done] { done(broken ? std::vector<uint8_t>{} : data); });
            }
        };
        return std::make_unique<Decoder>(flow[opened++ % 2], broken);
    }
    void finish(int f) {
        const auto work = std::move(flow[f].front());
        flow[f].pop_front();
        work();
    }
};

c5::CodedField field(unsigned seq, bool key = false, int height = 240) {
    c5::CodedField f;
    f.width = 544, f.height = height, f.second = seq % 2, f.h264 = true, f.key = key, f.seq = seq;
    f.data = {uint8_t('a' + seq % 26)};
    return f;
}

struct Case {
    Browser browser;
    std::string out;  // lo que sale: la letra de cada campo, o '-' si no se pudo
    H264Fields fields{[this](int, int) { return browser.open(); },
                      [this](const c5::CodedField &, const std::vector<uint8_t> &nv12) {
                          out += nv12.empty() ? '-' : char(nv12[0]);
                      }};
};

void inOrder() {
    Case c;
    for (unsigned k = 0; k < 4; ++k) c.fields.add(field(k, k < 2));
    c.browser.finish(1);
    c.browser.finish(1);
    check(c.out.empty(), "el segundo campo, antes que el primero: espera");
    c.browser.finish(0);
    check(c.out == "ab", "llega el primero: salen los dos, en orden");
    c.browser.finish(0);
    check(c.out == "abcd", "y los siguientes");
}

void afterALoss() {
    Case c;
    for (unsigned k : {0u, 1u, 2u, 4u, 5u}) c.fields.add(field(k, k < 2));  // falta el 3
    check(c.browser.flow[0].size() == 2 && c.browser.flow[1].size() == 1, "tras perder uno, no se decodifican");
    c.fields.add(field(6, true));
    check(c.browser.flow[0].size() == 3, "hasta la siguiente imagen entera");
}

void whenItCannot() {
    Case c;
    c.browser.broken = true;
    for (unsigned k = 0; k < 39; ++k) c.fields.add(field(k, true)), c.browser.finish(k % 2);
    check(!c.fields.failed() && c.out == std::string(39, '-'), "39 campos sin imagen: aun se espera");
    c.fields.add(field(39, true)), c.browser.finish(1);
    check(c.fields.failed(), "40 seguidos: no hay forma");

    Case once;
    once.browser.broken = true;
    for (unsigned k = 0; k < 39; ++k) once.fields.add(field(k, true)), once.browser.finish(k % 2);
    once.browser.broken = false;
    once.fields.add(field(39, true)), once.browser.finish(1);
    once.browser.broken = true;
    once.fields.add(field(40, true)), once.browser.finish(0);
    check(!once.fields.failed(), "con una imagen entre medias, se empieza a contar otra vez");
}

// El navegador acepta los campos y no contesta: sin limite, el retraso y la memoria creceran sin parar
void whenItHangs() {
    Case c;
    for (unsigned k = 0; k < 30; ++k) c.fields.add(field(k, true));
    const size_t held = c.browser.flow[0].size() + c.browser.flow[1].size();
    check(held == 16 && !c.fields.failed(), "sin respuesta: no se guardan mas de 16 campos");
    for (unsigned k = 30; k < 60; ++k) c.fields.add(field(k, true));
    check(c.fields.failed(), "y si sigue asi, no hay forma");

    Case slow;
    for (unsigned k = 0; k < 20; ++k) slow.fields.add(field(k, k < 2));
    for (int k = 0; k < 8; ++k) slow.browser.finish(0), slow.browser.finish(1);
    slow.fields.add(field(20));
    check(slow.browser.flow[0].empty() && slow.out.size() == 16, "tras saltarse campos, los predichos no valen");
    slow.fields.add(field(21, true));
    check(slow.browser.flow[1].size() == 1, "y sigue por la siguiente imagen entera");
}

void anotherStandard() {  // de NTSC a PAL: otro tamano
    Case c;
    c.fields.add(field(0, true));
    c.fields.add(field(1, true));
    c.fields.add(field(2, true, 288));
    check(c.browser.opened == 4, "otro tamano: decodificadores nuevos");
    c.browser.finish(0);
    check(c.out == "c", "y lo que esperaba del anterior no estorba");
}

void withoutDecoder() {
    std::string out;
    H264Fields f([](int, int) { return std::unique_ptr<H264Decoder>(); },
                 [&](const c5::CodedField &, const std::vector<uint8_t> &p) { out += p.empty() ? '-' : 'x'; });
    f.add(field(0, true));
    check(out == "-", "sin decodificador: no hay imagen");
}
}  // namespace

int main() {
    inOrder();
    afterALoss();
    whenItCannot();
    whenItHangs();
    anotherStandard();
    withoutDecoder();
    std::printf(failures ? "\n%d FALLO(S)\n" : "\nOK\n", failures);
    return failures ? 1 : 0;
}
