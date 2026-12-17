#pragma once
#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QUrl>

#include <optional>

class QNetworkAccessManager;
class QTimer;

// Aviso de version nueva en el escritorio (Windows y Linux), como el de la version web (web/index.html): alli lo trae
// el service worker; aqui se pregunta a GitHub por la ultima release publicada (sin borradores ni prereleases).
namespace updates {

// La ultima release: su version ("0.20.0") y, si se puede actualizar sola, el paquete de este sistema y su SHA-256
struct Release {
    QString version;
    QUrl asset;         // vacio: sin paquete que se pueda instalar solo (solo el aviso para descargarlo)
    QByteArray sha256;  // 32 bytes
    QString notes;      // las novedades (Markdown, el texto de la release en GitHub)
};

// Lo que contesta GitHub (la API de releases), leido aqui: dentro solo circula Release. Nada si no es JSON, no trae
// etiqueta o la etiqueta no es una version (vX.Y.Z o X.Y.Z, solo numeros). El paquete, solo si es el que acaba en
// suffix, se descarga por https de las releases de este repo (kRepoUrl) y trae su SHA-256 ("digest" de GitHub). Las
// novedades, recortadas a kMaxNotes caracteres.
inline constexpr int kMaxNotes = 20000;
std::optional<Release> latestRelease(const QByteArray &json, const QString &suffix);
// el final del nombre del paquete de este sistema (como lo publica .github/workflows/build.yml)
QString assetSuffix();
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
    void stop();
    static QUrl latestApiUrl();

signals:
    void available(const updates::Release &release);

private:
    void ask();

    QString current_;
    QString told_;  // la ultima de la que se aviso
    QUrl url_;
    QNetworkAccessManager *net_;
    QTimer *timer_;
};

}  // namespace updates

Q_DECLARE_METATYPE(updates::Release)
