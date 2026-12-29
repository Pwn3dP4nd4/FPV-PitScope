#include "pinned_channels.h"

#include <QSettings>
#include <QStringList>

#include "app_settings.h"
#include "channel_names.h"

namespace pinned {

namespace {
const char kKey[] = "video/pinnedChannels";
const QLatin1String kHdz("hdz:");  // el prefijo de HDZero, el de las mangas
}  // namespace

QString Channel::key() const { return hdzero ? kHdz + name : name; }

double Channel::mhz() const { return chnames::channelMHz(name); }

std::optional<Channel> parse(const QString &key) {
    Channel c;
    c.hdzero = key.startsWith(kHdz);
    c.name = c.hdzero ? key.mid(kHdz.size()) : key;
    if (chnames::channelMHz(c.name) <= 0) return std::nullopt;
    if (c.hdzero && !chnames::hdzeroChannel(c.name)) return std::nullopt;
    return c;
}

bool contains(const QVector<Channel> &list, const Channel &c) { return list.contains(c); }

QVector<Channel> toggled(QVector<Channel> list, const Channel &c) {
    if (!list.removeAll(c)) list.push_back(c);
    return list;
}

QVector<Channel> load() {
    QVector<Channel> out;
    for (const QString &k : appSettings().value(kKey).toStringList())
        if (const auto c = parse(k); c && !out.contains(*c)) out.push_back(*c);
    return out;
}

void save(const QVector<Channel> &list) {
    QStringList keys;
    for (const Channel &c : list) keys << c.key();
    appSettings().setValue(kKey, keys);
}

}  // namespace pinned
