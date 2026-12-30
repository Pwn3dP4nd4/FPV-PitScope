#pragma once
#include "backend.h"

class QTimer;

// Backend de demostracion: sin hardware. Barras de color y dos pilotos falsos (opcion --demo).
class StubBackend : public Backend {
    Q_OBJECT
public:
    explicit StubBackend(QObject *parent = nullptr);
    QString name() const override { return QStringLiteral("demo"); }
    // Analizador: escenario de carrera (test/analyzer_shot.cpp --race): cuatro analogicos en R1, R3, R6 y R8 y, desde
    // el barrido 5, un VTX ajeno encima de R3 (y desde el 8 otro encima de R6); un barrido cada 200 ms. Antes de startSurvey.
    void setRaceDemo(bool on) { race_ = on; }

    // El VTX de demostracion, en esta frecuencia aunque se sintonice otra (test/main_window_shot.cpp --vtx); 0: donde
    // se sintonice. Antes de conectar.
    void setVtx(double mhz) { vtxMHz_ = mhz; }

public slots:
    void openDevice() override;
    void closeDevice() override;
    void startScan() override;
    void setScanChannels(const QVector<double> &mhz, const QVector<double> &hdzeroMHz) override {
        scanMHz_ = mhz + hdzeroMHz;
    }
    void watch(double freqMHz) override;
    // HDZero: como la radio, en la frecuencia de su canal y a 40 MS/s; la demo no tiene su imagen (sin fotogramas)
    void watchHdzero(double freqMHz) override;
    void stop() override;
    void startSurvey(double loMHz, double hiMHz) override;
    void stopSurvey() override;
    void setSurveyMemory(double seconds) override { memory_ = seconds; }
    void setSurveyShots(const QVector<QPair<double, double>> &bands) override { shots_ = bands; }

private:
    void tick();
    void ensureTimer();
    void emitIdle();
    QTimer *timer_ = nullptr;
    int n_ = 0;
    double watching_ = 0;
    bool watchingHdz_ = false;  // watchHdzero
    double vtxMHz_ = 0;
    QVector<double> scanMHz_;  // vacio = todos
    QTimer *survey_ = nullptr;  // analizador simulado: un barrido por segundo
    double surveyLo_ = 0, surveyHi_ = 0;
    double memory_ = 60;  // con menos segundos, las rafagas simuladas se ven antes
    int sweeps_ = 0;
    bool race_ = false;
    QVector<QPair<double, double>> shots_;  // setSurveyShots: imagenes de los analogicos de carrera en estas bandas
    void surveyTick();
    void raceTick(SurveyData &d);
    void elrsTick(SurveyData &d);  // analizador de 2,4 GHz
    static QImage raceShot(double snr, int sweep);
};
