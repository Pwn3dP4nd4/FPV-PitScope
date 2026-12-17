#pragma once
#include <QObject>
#include <QString>
#include <QUrl>

#include <optional>

class QNetworkAccessManager;
class QTimer;

// Aviso de version nueva en el escritorio (Windows y Linux), como el de la version web (web/index.html): alli lo trae
// el service worker; aqui se pregunta a GitHub por la ultima release publicada (sin borradores ni prereleases).
namespace updates {

// Lo que contesta GitHub (la API de releases), leido aqui: dentro solo circula la version ("0.20.0"). Nada si no es
// JSON, no trae etiqueta o la etiqueta no es una version (vX.Y.Z o X.Y.Z, solo numeros).
std::optional<QString> latestVersion(const QByteArray &json);
// si version es posterior a current (por numeros: 0.100 > 0.99)
bool isNewer(const QString &version, const QString &current);

// Pregunta al abrir y cada hora (la app se deja abierta horas en la pista, como en la web). Sin red o sin respuesta,
// nada: ya preguntara otra vez. Avisa de cada version nueva una vez.
class Checker : public QObject {
    Q_OBJECT
public:
    // url: la de GitHub; las pruebas le pasan un fichero (file://)
    explicit Checker(const QString &current, const QUrl &url = latestApiUrl(), QObject *parent = nullptr);
    void start();
    static QUrl latestApiUrl();

signals:
    void available(const QString &version);

private:
    void ask();

    QString current_;
    QString told_;  // la ultima de la que se aviso
    QUrl url_;
    QNetworkAccessManager *net_;
    QTimer *timer_;
};

}  // namespace updates
