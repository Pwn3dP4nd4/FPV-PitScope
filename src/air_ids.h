#pragma once
// Quien es cada piloto en el aire de un barrido a otro, durante un analisis: "mio" va con esa clave (Pilot::airId).
// Analogico con canal: su canal ("R4"), como lo ve el usuario. Los demas, por su frecuencia: sin canal no hay otra
// cosa, y el de una digital depende de como se clasifique en cada barrido (HDZero lo tiene; si sale "digital", no).
// No vale la frecuencia de cada barrido: baila, y los centros de DJI acaban en .5 (5768.5: 5768 o 5769). Se sigue a
// cada una desde donde se vio la ultima vez, tambien si se apaga y vuelve, y nunca dos pilotos son el mismo.
#include <QSet>
#include <QString>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <vector>

#include "backend.h"  // Pilot

class AirIds {
   public:
    void reset() { known_.clear(); }

    void assign(QVector<Pilot> &now) {
        for (Pilot &p : now) p.airId = byChannel(p) ? p.name : QString();
        // cada uno con el suyo: las parejas, de la mas cercana a la mas lejana
        struct Pair {
            double d;
            int pilot;
            size_t known;
        };
        std::vector<Pair> pairs;
        for (int i = 0; i < now.size(); i++)
            for (size_t k = 0; k < known_.size(); k++) {
                const double d = std::fabs(now[i].freqMHz - known_[k].mhz);
                if (!byChannel(now[i]) && now[i].isDigital() == known_[k].digital && d < kSameMhz)
                    pairs.push_back({d, i, k});
            }
        std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.d < b.d; });
        std::vector<bool> used(known_.size(), false);
        for (const Pair &c : pairs) {
            if (used[c.known] || !now[c.pilot].airId.isEmpty()) continue;
            used[c.known] = true;
            known_[c.known].mhz = now[c.pilot].freqMHz;
            now[c.pilot].airId = known_[c.known].id;
        }
        for (Pilot &p : now)
            if (p.airId.isEmpty()) {
                p.airId = newId(p);
                known_.push_back({p.airId, p.freqMHz, p.isDigital()});
            }
    }

   private:
    // la radio toma por la misma dos senales a menos de esto (Radio::merge_pilots)
    static constexpr double kSameMhz = 4;

    struct Known {
        QString id;
        double mhz;  // donde se vio la ultima vez
        bool digital;
    };

    static bool byChannel(const Pilot &p) { return !p.isDigital() && !p.name.isEmpty(); }

    // "5768", "5768#2"...: no coincide con la de otra ni con un canal
    QString newId(const Pilot &p) const {
        QSet<QString> taken;
        for (const Known &k : known_) taken.insert(k.id);
        const QString base = QString::number(p.freqMHz, 'f', 0);
        QString id = base;
        for (int n = 2; taken.contains(id); n++) id = base + QLatin1Char('#') + QString::number(n);
        return id;
    }

    std::vector<Known> known_;
};
