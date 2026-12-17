#pragma once
#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;

// El aviso de version nueva del escritorio, de lado a lado encima de la ventana: el texto, Descargar (la pagina de la
// release en el navegador: la app no se actualiza sola) y Mas tarde (hasta que haya otra). Como el de la web
// (web/index.html, mismos colores), no se ve en carrera ni en pantalla completa.
class UpdateBanner : public QWidget {
    Q_OBJECT
public:
    explicit UpdateBanner(QWidget *parent = nullptr);
    void offer(const QString &version);  // la de updates::Checker
    void setRacing(bool on);
    void setFullScreen(bool on);

protected:
    void changeEvent(QEvent *e) override;

private:
    void retranslate();
    void refresh();

    QLabel *text_;
    QPushButton *download_, *later_;
    QString version_;        // la ofrecida; vacia: ninguna
    bool dismissed_ = false;  // Descargar o Mas tarde, con esta version
    bool racing_ = false, fullScreen_ = false;
};
