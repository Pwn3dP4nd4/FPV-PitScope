#pragma once
#include <QNetworkReply>

// Corta una respuesta de red (OperationCanceledError) si pasa de max bytes: quien contesta puede no ser quien se
// espera (la direccion de RotorHazard la escribe el usuario) y sin limite llenaria la memoria o el disco. Se mira lo
// que dice que va a mandar, lo que espera a que se lea y lo recibido: downloadProgress solo, no basta (Qt lo da
// espaciado y 5 MB de este mismo PC acaban antes del primero)
inline void limitReply(QNetworkReply *reply, qint64 max) {
    const auto check = [reply, max](qint64 bytes) {
        if (bytes > max && reply->isRunning()) reply->abort();
    };
    QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [reply, check] {
        check(reply->header(QNetworkRequest::ContentLengthHeader).toLongLong());
    });
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, check] { check(reply->bytesAvailable()); });
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [check](qint64 received) { check(received); });
}

// lo mas que ocupa una respuesta JSON (la de una release de GitHub, con sus notas, ~20 KB; la del plugin, ~2 KB)
inline constexpr qint64 kMaxJsonReply = 4 * 1024 * 1024;
