#pragma once
// Quien es cada piloto en el aire de un barrido a otro, durante un analisis: "mio" va con esa clave (Pilot::airId).
// No vale el canal: el de un analogico cambia si el usuario elige otro de los posibles ("R5/A4") o si la medida pasa
// de uno a otro, y el de una digital depende de como se clasifique en cada barrido (HDZero lo tiene; si sale
// "digital", no). Ni la frecuencia de cada barrido: baila, y los centros de DJI acaban en .5 (5768.5: 5768 o 5769).
// Se sigue a cada una desde donde se vio la ultima vez (un analogico, tambien si se mide algo mas lejos con el mismo
// canal), tambien si se apaga y vuelve, y nunca dos pilotos son el mismo.
#include <QSet>
#include <QString>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "backend.h"  // Pilot

class AirIds {
   public:
    void reset() { known_.clear(); }

    void assign(QVector<Pilot> &now) {
        for (Pilot &p : now) p.airId.clear();
        // cada uno con el suyo: las parejas, de la mas cercana a la mas lejana
        struct Pair {
            double d;
            int pilot;
            size_t known;
        };
        std::vector<Pair> pairs;
        for (int i = 0; i < now.size(); i++)
            for (size_t k = 0; k < known_.size(); k++) {
                const double d = std::fabs(now[i].freqMHz - known_[k].last.freqMHz);
                if (now[i].isDigital() == known_[k].last.isDigital() &&
                    (d < kSameMhz || sameChannel(now[i], known_[k])))
                    pairs.push_back({d, i, k});
            }
        std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.d < b.d; });
        std::vector<bool> used(known_.size(), false);
        for (const Pair &c : pairs) {
            if (used[c.known] || !now[c.pilot].airId.isEmpty()) continue;
            used[c.known] = true;
            now[c.pilot].airId = known_[c.known].id;
            known_[c.known].last = now[c.pilot];
        }
        for (Pilot &p : now)
            if (p.airId.isEmpty()) {
                p.airId = newId(p);
                known_.push_back({p.airId, p});
            }
    }

    // Un piloto que aun no se ha visto (anadido a mano, en su canal): su clave, la que tendra al verse. Si ya se
    // conoce uno en su canal (o a menos de kSameMhz, una digital), la de ese
    QString add(const Pilot &p) {
        for (const Known &k : known_)
            if (k.last.isDigital() == p.isDigital() &&
                (sameChannel(p, k) || (p.isDigital() && std::fabs(p.freqMHz - k.last.freqMHz) < kSameMhz)))
                return k.id;
        Known k{newId(p), p};
        k.last.airId = k.id;
        known_.push_back(k);
        return k.id;
    }

    // como se vio por ultima vez (o como se anadio); nada si no se conoce
    std::optional<Pilot> last(const QString &id) const {
        for (const Known &k : known_)
            if (k.id == id) return k.last;
        return std::nullopt;
    }

   private:
    // la radio toma por la misma dos senales a menos de esto (Radio::merge_pilots)
    static constexpr double kSameMhz = 4;

    struct Known {
        QString id;
        Pilot last;  // como se vio la ultima vez (su canal y donde estaba)
    };

    static bool sameChannel(const Pilot &p, const Known &k) {
        return !p.isDigital() && !p.name.isEmpty() && p.name == k.last.name;
    }

    // el canal con que se vio primero un analogico ("R4") o los MHz ("5768"); si ya es de otra, "R4#2"...
    QString newId(const Pilot &p) const {
        QSet<QString> taken;
        for (const Known &k : known_) taken.insert(k.id);
        const QString base = p.isDigital() || p.name.isEmpty() ? QString::number(p.freqMHz, 'f', 0) : p.name;
        QString id = base;
        for (int n = 2; taken.contains(id); n++) id = base + QLatin1Char('#') + QString::number(n);
        return id;
    }

    std::vector<Known> known_;
};
