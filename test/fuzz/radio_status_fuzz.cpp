// Fuzzing de la lectura del estado de fpv::Radio (radio::parseStatus, parsePilots): el JSON de status_json, como lo
// lee src/radio_backend.cpp. Semillas: las lineas de estado de radio_sim (scripts/fuzz.sh)
#include <QJsonDocument>
#include <QJsonObject>

#include "radio_status.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const QJsonDocument doc =
        QJsonDocument::fromJson(QByteArray::fromRawData(reinterpret_cast<const char *>(data), qsizetype(size)));
    if (!doc.isObject()) return 0;
    const QJsonObject o = doc.object();
    const RadioStatus s = radio::parseStatus(o);
    (void)radio::rxFailure(s);
    (void)radio::modeKey(s.mode);
    (void)radio::pilotsKey(radio::parsePilots(o));
    return 0;
}
