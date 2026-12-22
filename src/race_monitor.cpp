#include "race_monitor.h"

#include <algorithm>
#include <cmath>

namespace race {

namespace {
// La SNR de un piloto en un barrido es un numero suelto (un paso del barrido mide unos ms): la mediana dice como le
// va normalmente y el percentil 10 como de mal se ve en sus peores momentos, que es lo que nota el piloto (cortes de
// imagen) y lo que se usa para la calidad. Con interpolacion entre los dos valores vecinos: con pocos barridos un
// valor suelto no salta de golpe de un extremo al otro.
float percentile(const std::vector<float> &sorted, double p) {
    if (sorted.empty()) return 0;
    const double pos = p * static_cast<double>(sorted.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(pos));
    const size_t hi = std::min(lo + 1, sorted.size() - 1);
    const double t = pos - static_cast<double>(lo);
    return static_cast<float>(sorted[lo] + (sorted[hi] - sorted[lo]) * t);
}

// Una senal es la del piloto de un fijado si es del mismo sistema y su centro esta cerca: un VTX analogico se
// desvia unos MHz de su canal y un HDZero se mide con el error del barrido. Un analogico encima de un HDZero (o al
// reves) no es su piloto aunque este en la misma frecuencia: es otro sistema, un intruso. Un DJI tampoco es nunca el
// de un HDZero (se reconoce por su trama); una digital sin identificar si puede serlo: un HDZero medido a mas de 2 MHz
// de su canal sale asi.
bool same_system(VideoSystem s, const advisor::Candidate &c) {
    switch (s) {
    case VideoSystem::Analog: return !c.hdzero;
    case VideoSystem::HDZero:
    case VideoSystem::OtherDigital: return c.hdzero;
    case VideoSystem::Dji: break;
    }
    return false;
}
bool matches(const advisor::Signal &s, const advisor::Candidate &c) {
    return same_system(s.system, c) && std::fabs(s.mhz - c.mhz) < kMatchMhz;
}

// Una senal ajena pisa el canal si sus anchos se solapan (el gap < 0 de advisor::rate); una digital junto a un canal
// analogico, tambien si queda a menos de kDigitalGuardMhz de su borde
bool overlaps(const advisor::Signal &s, const advisor::Candidate &c) {
    const double gap = std::fabs(s.mhz - c.mhz) - (advisor::width(s) + advisor::width(c)) / 2;
    return gap < (s.digital() && !c.hdzero ? kDigitalGuardMhz : 0);
}
}  // namespace

Look look(float snr_db, bool intruder) {
    if (intruder || snr_db < kLowSnrDb) return Look::Bad;
    return snr_db < kLowSnrDb + kRecoverDb ? Look::Fair : Look::Good;
}

void Monitor::start(const std::vector<advisor::Candidate> &pinned) {
    health_.clear();
    for (const auto &c : pinned) {
        ChannelHealth h;
        h.ch = c;
        health_.push_back(h);
    }
    const size_t n = health_.size();
    snr_.assign(n, {});
    drift_.assign(n, {});
    first_.assign(n, -1);
    last_.assign(n, -1);
    cost_sum_.assign(n, 0);
    held_.assign(n, std::nullopt);
    last_bins_.clear();
    foreign_.clear();
    recent_.clear();
    wifi_.clear();
    sweeps_ = 0;
}

void Monitor::reset(size_t i) {
    ChannelHealth h;
    h.ch = health_[i].ch;
    health_[i] = h;
    snr_[i].clear();
    drift_[i].clear();
    first_[i] = last_[i] = -1;
    cost_sum_[i] = 0;
    held_[i].reset();
}

std::vector<int> Monitor::match_pilots(const std::vector<advisor::Signal> &now) const {
    // De cada senal, el fijado con el que casa (el mas cercano, por si dos fijados estuvieran a menos de kMatchMhz)
    // y de cada fijado, la senal de su piloto (la mas cercana, si hubiera dos)
    const size_t n = health_.size();
    std::vector<int> pilot(n, -1);
    for (size_t s = 0; s < now.size(); s++) {
        int best = -1;
        double bd = kMatchMhz;
        for (size_t i = 0; i < n; i++) {
            if (!matches(now[s], health_[i].ch)) continue;
            const double d = std::fabs(now[s].mhz - health_[i].ch.mhz);
            if (d < bd) {
                bd = d;
                best = static_cast<int>(i);
            }
        }
        if (best < 0) continue;
        const int p = pilot[best];
        if (p < 0 || bd < std::fabs(now[p].mhz - health_[best].ch.mhz)) pilot[best] = static_cast<int>(s);
    }
    return pilot;
}

std::vector<bool> Monitor::own_signals(const std::vector<advisor::Signal> &now, const std::vector<int> &pilot) {
    // solo la de su piloto es propia: otra que tambien case con el mismo fijado es de alguien mas (un intruso)
    std::vector<bool> own(now.size(), false);
    for (int p : pilot)
        if (p >= 0) own[p] = true;
    return own;
}

void Monitor::remember_foreign() {
    // las ajenas de los ultimos kForeignMemory barridos (una que sale a ratos tambien cuenta para suggest)
    for (const auto &f : foreign_) {
        bool found = false;
        for (auto &r : recent_)
            if (r.s.digital() == f.digital() && std::fabs(r.s.mhz - f.mhz) < kMatchMhz) {
                r.s = f;
                r.sweep = sweeps_;
                found = true;
                break;
            }
        if (!found) recent_.push_back({f, sweeps_});
    }
    recent_.erase(std::remove_if(recent_.begin(), recent_.end(),
                                 [&](const Recent &r) { return sweeps_ - r.sweep >= kForeignMemory; }),
                  recent_.end());
}

void Monitor::update_health(size_t i, int pilot, const std::vector<advisor::Signal> &now,
                            const std::vector<advisor::Wifi> &wifi) {
    ChannelHealth &h = health_[i];
    const int sw = h.sweeps++;  // indice local: desde start() o desde que se movio
    if (pilot >= 0) {
        h.seen++;
        // la SNR, solo de una medida de este barrido: la de un piloto que sigue en el aire sin medirse de nuevo
        // es la de antes (o 0, segun el backend) y contaria otra vez
        if (now[pilot].fresh) snr_[i].push_back(now[pilot].snr_db);
        const double off = now[pilot].mhz - h.ch.mhz;
        if (now[pilot].fresh && !now[pilot].digital() && std::fabs(off) > advisor::kDriftMHz) {
            drift_[i].push_back(static_cast<float>(off));
            h.drifted++;
            auto d = drift_[i];
            std::sort(d.begin(), d.end());
            h.drift_mhz = percentile(d, 0.5);
        }
        if (first_[i] < 0) first_[i] = sw;
        last_[i] = sw;
    }
    // las senales ajenas que pisan su canal cuentan en intruders; su energia se quita aqui para no contarlas
    // otra vez en la interferencia del canal (lo que asoma de las que solo estan cerca si cuenta)
    const std::vector<advisor::Bin> *cb = &last_bins_;
    std::vector<advisor::Bin> masked;
    const int before = h.intruders;
    h.now_intruder.reset();
    for (const auto &f : foreign_)
        if (overlaps(f, h.ch)) {
            if (cb == &last_bins_) {
                h.intruders++;
                h.now_intruder = f;
                masked = last_bins_;
                cb = &masked;
            }
            advisor::mask_signal(masked, f, now);
        }
    // sin vecinos (seen vacio): lo que se mide es el canal, no si esta ocupado (los ajenos van en intruders)
    cost_sum_[i] += advisor::rate(h.ch, *cb, {}, wifi).cost;
    const bool intruder = h.intruders > before;
    const bool measured = pilot >= 0 && now[pilot].fresh;
    h.now = measured ? look(now[pilot].snr_db, intruder) : Look::Unknown;
    h.now_db = measured ? now[pilot].snr_db - (intruder ? kIntruderCost : 0) : 0;
    h.now_seen = pilot >= 0;
    h.now_snr = measured ? now[pilot].snr_db : 0;

    auto v = snr_[i];
    std::sort(v.begin(), v.end());
    h.snr_med = percentile(v, 0.5);
    h.snr_low = percentile(v, 0.1);
    // solo cuenta como corte lo que falta entre la primera y la ultima vez que se vio: antes aun no habia
    // salido y despues ya ha aterrizado (o se ha quedado sin bateria: eso no lo arregla un canal)
    const int span = first_[i] < 0 ? 0 : last_[i] - first_[i] + 1;
    h.lost = span - h.seen;
    h.channel_cost = static_cast<float>(cost_sum_[i] / h.sweeps);
    h.penalty = h.channel_cost + kIntruderCost * static_cast<float>(h.intruders) / static_cast<float>(h.sweeps);
    h.quality = h.snr_low - h.penalty;
    if (span > 0) h.quality -= kLostCost * static_cast<float>(h.lost) / static_cast<float>(span);
}

void Monitor::update(const std::vector<advisor::Bin> &bins, int averaged, const std::vector<advisor::Signal> &now,
                     const std::vector<advisor::Wifi> &wifi) {
    sweeps_++;
    const std::vector<int> pilot = match_pilots(now);
    const std::vector<bool> own = own_signals(now, pilot);
    // Las senales de los pilotos propios no son interferencia de nadie (ni del suyo ni de los vecinos, por las
    // bandas laterales): se quitan todas del espectro. Lo que queda debajo de cada portadora no se ve, pero si lo
    // que asoma fuera de su ancho, las redes recordadas y el canal entero en los barridos en que su piloto no esta.
    last_bins_ = bins;
    for (size_t s = 0; s < now.size(); s++)
        if (own[s]) advisor::mask_signal(last_bins_, now[s], now);  // el nivel de alrededor, sin otras senales
    // un fijado que ha dejado de verse (la radio lo deja de listar a los 3 barridos sin video): su senal sigue en la
    // media del espectro hasta averaged barridos despues. Medido (2026-12-04, R1 tapado): sin quitarla, su canal
    // costaba 7,6 dB en el barrido 10 y se recomendaba moverlo a R2 por "interferencia"
    // Se quita con la SNR mas alta que aun puede estar en la media: visto flojo justo antes (medido: SNR 6,7, lock
    // 0,65), el anillo de mask_signal caia en las bandas laterales de cuando estaba a 44 dB y su canal costaba 3 dB
    for (size_t i = 0; i < held_.size(); i++) {
        auto &h = held_[i];
        if (pilot[i] >= 0) {
            const advisor::Signal &p = now[pilot[i]];
            const bool peak = !h || sweeps_ - h->peak_seen >= averaged || p.snr_db >= h->peak;
            h = peak ? Held{p, sweeps_, p.snr_db, sweeps_} : Held{p, sweeps_, h->peak, h->peak_seen};
        } else if (h && sweeps_ - h->seen >= averaged) {
            h.reset();
        }
        if (!h) continue;
        advisor::Signal m = h->s;
        m.snr_db = h->peak;
        advisor::mask_signal(last_bins_, m, now);
    }
    foreign_.clear();
    for (size_t s = 0; s < now.size(); s++)
        if (!own[s]) foreign_.push_back(now[s]);
    wifi_ = wifi;
    remember_foreign();
    for (size_t i = 0; i < health_.size(); i++) update_health(i, pilot[i], now, wifi);
}

void Monitor::moved(int i, const advisor::Candidate &c) {
    if (i < 0 || i >= static_cast<int>(health_.size())) return;
    reset(static_cast<size_t>(i));
    health_[i].ch = c;
}

int present(const std::vector<advisor::Candidate> &pinned, const std::vector<advisor::Signal> &now) {
    const std::vector<Seat> seats = roll_call(pinned, now);
    return static_cast<int>(std::count_if(seats.begin(), seats.end(), [](const Seat &s) { return s.pilot >= 0; }));
}

std::vector<Seat> roll_call(const std::vector<advisor::Candidate> &pinned, const std::vector<advisor::Signal> &now) {
    std::vector<Seat> out(pinned.size());
    std::vector<int> loose;  // las que no casan con ningun fijado
    const auto off = [&](int k, size_t i) { return std::fabs(now[k].mhz - pinned[i].mhz); };
    for (int k = 0; k < static_cast<int>(now.size()); k++) {
        int best = -1;
        for (size_t i = 0; i < pinned.size(); i++)
            if (matches(now[k], pinned[i]) && (best < 0 || off(k, i) < off(k, best))) best = static_cast<int>(i);
        if (best < 0) loose.push_back(k);
        else if (int &p = out[best].pilot; p < 0 || off(k, best) < off(p, best)) p = k;
    }
    for (size_t i = 0; i < pinned.size(); i++)
        if (out[i].pilot < 0)
            for (int k : loose)
                if (same_system(now[k].system, pinned[i])) out[i].maybe.push_back(k);
    return out;
}

void AutoRun::arm() {
    if (phase_ != Phase::Idle) return;
    phase_ = Phase::Armed;
    present_ = 0;
}

void AutoRun::disarm() {
    if (phase_ != Phase::Armed) return;
    phase_ = Phase::Idle;
    present_ = 0;
}

void AutoRun::start(double t) {
    phase_ = Phase::Running;
    present_ = 0;
    run_ = Run{};
    run_.lastPresentT = t;
}

void AutoRun::stop() { phase_ = Phase::Idle; }

void AutoRun::pinsChanged() { run_.pinLastT.clear(); }

bool AutoRun::waiting(const std::vector<advisor::Candidate> &pinned, const std::vector<advisor::Signal> &now,
                      int want) {
    if (phase_ != Phase::Armed || pinned.empty()) return false;
    present_ = race::present(pinned, now);
    return present_ >= want;
}

AutoRun::Flight AutoRun::flying(const std::vector<advisor::Candidate> &pinned,
                                const std::vector<advisor::Signal> &now, double t, bool autoStop) {
    Flight out;
    if (phase_ != Phase::Running) return out;
    const size_t n = pinned.size();
    if (run_.pinLastT.size() != n) run_.pinLastT.assign(n, -1);
    std::vector<int> here;
    for (size_t i = 0; i < n; i++)
        if (race::present({pinned[i]}, now) > 0) {
            here.push_back(static_cast<int>(i));
            run_.pinLastT[i] = t;
        }
    if (race::present(pinned, now) == 0) {
        // solo si ya ha salido alguno: recien empezada a mano puede que aun no haya despegado nadie
        out.stop = autoStop && run_.seenAny && t - run_.lastPresentT >= kLandedS;
        return out;
    }
    run_.lastPresentT = t;
    run_.seenAny = true;
    // los demas ya han aterrizado (vistos en esta carrera y no desde hace kLandedS) y quedan solo unos pocos
    size_t landed = 0;
    for (size_t i = 0; i < n; i++)
        if (std::find(here.begin(), here.end(), static_cast<int>(i)) == here.end() && run_.pinLastT[i] >= 0 &&
            t - run_.pinLastT[i] >= kLandedS)
            landed++;
    if (autoStop && !run_.lingerWarned && !here.empty() && landed > 0 && here.size() + landed == n &&
        here.size() < n) {
        run_.lingerWarned = true;
        out.lingering = here;
    }
    return out;
}

std::vector<std::vector<int>> already_on(const std::vector<advisor::Pick> &picks,
                                         const std::vector<advisor::Signal> &mine) {
    std::vector<std::vector<int>> on(picks.size());
    std::vector<bool> placed(mine.size(), false);
    for (size_t p = 0; p < picks.size(); p++) {
        if (picks[p].pinned) continue;
        for (size_t k = 0; k < mine.size(); k++)
            if (!placed[k] && matches(mine[k], picks[p].r.ch)) {
                placed[k] = true;
                on[p].push_back(static_cast<int>(k));
            }
    }
    return on;
}

int Monitor::worst() const {
    int w = -1;
    for (size_t i = 0; i < health_.size(); i++) {
        if (health_[i].seen == 0) continue;  // no ha salido: no hay video que juzgar
        if (w < 0 || health_[i].quality < health_[w].quality) w = static_cast<int>(i);
    }
    return w;
}

std::vector<int> Monitor::move_order() const {
    // De peor a mejor video: mover a un piloto en plena carrera tiene un coste (aterrizar, cambiar el VTX), asi que
    // no se busca el reparto optimo sino arreglar a los que lo estan pasando peor, uno a uno
    std::vector<int> order;
    for (size_t i = 0; i < health_.size(); i++)
        if (health_[i].seen > 0) order.push_back(static_cast<int>(i));
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return health_[a].quality < health_[b].quality; });
    return order;
}

std::vector<advisor::Candidate> Monitor::free_channels(const ChannelHealth &h,
                                                       const std::vector<advisor::Candidate> &pool,
                                                       const std::vector<advisor::Signal> &foreign) const {
    // candidatos de su sistema, sin el canal en que ya esta (ni otro casi en la misma frecuencia: otra banda) ni
    // los que esten a menos de la separacion minima de una senal ajena: lo que esta tiene pegado a su canal no se
    // ve si cae bajo la portadora de un fijado (se quita con su senal), asi que se le pide lo mismo que a un fijado
    std::vector<advisor::Candidate> cand;
    for (const auto &c : pool) {
        bool ok = c.hdzero == h.ch.hdzero && std::fabs(c.mhz - h.ch.mhz) >= kMatchMhz;
        for (const auto &f : foreign) {
            const advisor::Candidate fc{f.name, f.mhz, f.digital(), f.digital() ? f.bw_mhz : 0};
            ok = ok && std::fabs(f.mhz - c.mhz) >= advisor::min_spacing(fc, c);
        }
        if (ok) cand.push_back(c);
    }
    return cand;
}

std::optional<Move> Monitor::suggest_for(int i, const std::vector<advisor::Candidate> &chans,
                                         const std::vector<advisor::Candidate> &cand,
                                         const std::vector<advisor::Signal> &foreign) const {
    const ChannelHealth &h = health_[i];
    std::vector<advisor::Candidate> others;
    for (size_t j = 0; j < chans.size(); j++)
        if (static_cast<int>(j) != i) others.push_back(chans[j]);
    // lo que se gana: lo atribuible a su canal actual (interferencia e intrusos) contra el coste del nuevo. La
    // SNR baja y los cortes no entran: con el canal limpio no se arreglan cambiando de canal
    const auto best = best_channel(h.ch, others, cand, foreign);
    if (!best || h.penalty - best->cost < kMoveMinGainDb) return std::nullopt;
    Move mv;
    mv.from = i;
    mv.to = best->ch;
    mv.gain_db = h.penalty - best->cost;
    mv.cause = static_cast<float>(h.intruders) / static_cast<float>(h.sweeps) > 0.2f ? Cause::Intruder
                                                                                       : Cause::Interference;
    return mv;
}

// el canal c no es el actual (from) ni pisa a los demas
bool Monitor::fits(const advisor::Candidate &c, const advisor::Candidate &from,
                   const std::vector<advisor::Candidate> &others) {
    bool ok = std::fabs(c.mhz - from.mhz) >= kMatchMhz;
    for (const auto &o : others) ok = ok && std::fabs(o.mhz - c.mhz) >= advisor::min_spacing(o, c);
    return ok;
}

// el elegido por la busqueda (no fijado) del sistema de from, entre cand; se comprueba que no pisa a los demas por
// si no hubiera sitio (advise lo devuelve igual, con complete = false)
std::optional<advisor::Rating> Monitor::best_channel(const advisor::Candidate &from,
                                                     const std::vector<advisor::Candidate> &others,
                                                     const std::vector<advisor::Candidate> &cand,
                                                     const std::vector<advisor::Signal> &foreign) const {
    int n_a = 0, n_h = 0;
    for (const auto &o : others) (o.hdzero ? n_h : n_a)++;
    (from.hdzero ? n_h : n_a)++;  // el que se busca
    const std::vector<advisor::Candidate> none;
    const auto adv = advisor::advise(last_bins_, foreign, from.hdzero ? none : cand, from.hdzero ? cand : none,
                                     n_a, n_h, &wifi_, others);
    const advisor::Pick *best = nullptr;
    for (const auto &pk : adv.picks) {
        if (pk.pinned || pk.r.ch.hdzero != from.hdzero || !fits(pk.r.ch, from, others)) continue;
        if (!best || pk.r.cost < best->r.cost) best = &pk;
    }
    if (!best) return std::nullopt;
    return best->r;
}

std::vector<Move> Monitor::suggest_all(const std::vector<advisor::Candidate> &analog,
                                       const std::vector<advisor::Candidate> &hdzero) const {
    // cada recomendacion cuenta con las anteriores ya aplicadas (sus canales nuevos), para que se puedan aplicar
    // todas a la vez
    std::vector<advisor::Candidate> chans;  // el reparto con las recomendaciones de este bucle aplicadas
    for (const auto &h : health_) chans.push_back(h.ch);
    std::vector<advisor::Signal> foreign;   // las ajenas recordadas: ocupadas y a guardar separacion con ellas
    for (const auto &r : recent_) foreign.push_back(r.s);
    std::vector<Move> out;
    for (int i : move_order()) {
        const ChannelHealth &h = health_[i];
        if (h.sweeps < kMinSweeps) continue;
        const auto cand = free_channels(h, h.ch.hdzero ? hdzero : analog, foreign);
        if (cand.empty()) continue;
        const auto mv = suggest_for(i, chans, cand, foreign);
        if (!mv) continue;
        out.push_back(*mv);
        chans[i] = mv->to;
    }
    return out;
}

std::optional<Move> Monitor::suggest(const std::vector<advisor::Candidate> &analog,
                                     const std::vector<advisor::Candidate> &hdzero) const {
    const auto all = suggest_all(analog, hdzero);
    if (all.empty()) return std::nullopt;
    return all.front();
}

}  // namespace race
