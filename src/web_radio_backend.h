#pragma once
#include <QTimer>
#include <QVector>

#include <optional>

#include "backend.h"
#include "radio_port.h"
#include "radio_status.h"

class QJsonObject;

// El RTL8812BU en el navegador: lo que hace RadioBackend en el escritorio, con la radio al otro lado de un RadioPort
// (un Worker). Va en el hilo de la ventana y no espera a nada. Sin grabar I/Q.
class WebRadioBackend : public Backend {
    Q_OBJECT
public:
    static constexpr int kRetryMs = 5000;  // entre intentos de reabrirlo, como RadioBackend::tryReconnect
    // Se queda con port. retryMs: otro solo en las pruebas, para no esperar
    explicit WebRadioBackend(RadioPort *port, QObject *parent = nullptr, int retryMs = kRetryMs);
    QString name() const override { return QStringLiteral("radio"); }

public slots:
    void setUserAsked(bool on) override { mayAsk_ = on; }  // solo entonces se pregunta por el adaptador
    void openDevice() override;
    void closeDevice() override;
    void startScan() override;
    void setScanChannels(const QVector<double> &mhz, const QVector<double> &hdzeroMHz) override;
    void watch(double freqMHz) override;
    void watchHdzero(double freqMHz) override;
    void stop() override;
    void setWatchRate(int rateSel) override;
    void setGain(double db) override;
    void startSurvey(double loMHz, double hiMHz) override;
    void stopSurvey() override;
    void setSurveyMemory(double seconds) override;
    void setSurveyShots(const QVector<QPair<double, double>> &bands) override;

private:
    // Closed: hasta que el usuario conecte. Lost: se perdio; al volver a enchufarlo se abre solo, y si sigue enchufado
    // pero no se deja abrir, se reintenta (retry_)
    enum class Link { Closed, Opening, Open, Lost, Reopening };
    void onOpened(RadioPort::Open result, const QString &why);
    void onEvent(const QByteArray &json);
    void onStatus(const QJsonObject &st);
    void onSurvey(const QJsonObject &e);
    void onPicture(RadioPort::Picture kind, const QImage &image, double mhz, double snrDb);
    bool handleFailure(const RadioStatus &s);  // true: ya no hay nada mas que hacer con este estado
    void adapterLost(const QString &why);
    void reopen();  // sin preguntar al usuario
    void order(const QByteArray &command);  // si esta abierto; si no, se pierde (como en RadioBackend)
    void work(const QByteArray &command);   // lo que la radio hace desde ahora; se repite al recuperarla
    void keep(QByteArray &setting, const QByteArray &command);  // un ajuste: ahora y en cada apertura

    RadioPort *port_;
    Link link_ = Link::Closed;
    QTimer retry_;  // en marcha solo en Lost, tras una reapertura fallida
    bool mayAsk_ = false;
    bool surveying_ = false;
    QByteArray work_;  // la ultima orden de escanear, ver o analizar; vacia, en reposo
    QByteArray channels_, rate_, gain_, memory_, shots_;  // los ajustes, como se le mandan
    QVector<Pilot> pilots_;
    QVector<PilotShot> newShots_;  // las que van en el siguiente surveyUpdated
    std::optional<QByteArray> shownPilots_;  // lo ultimo avisado (radio::pilotsKey); sin valor, avisar siempre
    qint64 lastRecoverMs_ = 0;  // 0: nunca
};
