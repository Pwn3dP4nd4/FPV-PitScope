#include "race_evidence.h"

namespace race {

void Evidence::start(size_t pilots) { pilots_.assign(pilots, Pilot{}); }

void Evidence::moved(int i) {
    if (i < 0 || i >= static_cast<int>(pilots_.size())) return;
    pilots_[i].open = false;
}

int Evidence::sweep(int i, Look look, float db, bool image) {
    if (i < 0 || i >= static_cast<int>(pilots_.size())) return -1;
    Pilot &p = pilots_[i];
    if (look == Look::Good) {
        p.open = false;
        return -1;
    }
    if (look == Look::Bad && !p.open) {
        p.episodes++;
        p.open = true;
        p.has_image = false;
    }
    if (!p.open || !image || look == Look::Unknown) return -1;
    // la primera imagen del episodio; despues, solo una peor: una Bad es peor que cualquier Fair (la Fair solo esta
    // si no llego imagen al empeorar) y, entre dos del mismo tipo, la de nota mas baja
    const bool bad = look == Look::Bad;
    if (p.has_image) {
        const bool worse = bad == !p.fair ? db < p.worst_db : bad;
        if (!worse) return -1;
    }
    p.has_image = true;
    p.worst_db = db;
    p.fair = !bad;
    return p.episodes - 1;
}

void Evidence::forgetImages() {
    for (Pilot &p : pilots_) p.has_image = false;
}

int Evidence::episodes(int i) const {
    return i >= 0 && i < static_cast<int>(pilots_.size()) ? pilots_[i].episodes : 0;
}

bool Evidence::open(int i) const { return i >= 0 && i < static_cast<int>(pilots_.size()) && pilots_[i].open; }

}  // namespace race
