#pragma once
#include <QPointer>
#include <QString>
#include <QWidget>

class QDialog;
class QLabel;
class QPushButton;

// El aviso de version nueva del escritorio, de lado a lado encima de la ventana: el texto, Novedades (el texto de la
// release, en una ventana aparte), Actualizar o Descargar y Mas tarde (hasta que haya otra). Actualizar, si ya esta
// descargada y se puede instalar sola (src/self_update.h): la pide con updateRequested. Si no, Descargar abre la
// pagina de la release en el navegador. Como el de la web (web/index.html, mismos colores), no se ve en carrera ni en
// pantalla completa.
class UpdateBanner : public QWidget {
    Q_OBJECT
public:
    explicit UpdateBanner(QWidget *parent = nullptr);
    void offer(const QString &version, const QString &notes, bool installable);
    void setRacing(bool on);
    void setFullScreen(bool on);

signals:
    void updateRequested();

protected:
    void changeEvent(QEvent *e) override;

private:
    void retranslate();
    void refresh();
    void showNotes();
    void act();  // Actualizar o Descargar

    QLabel *text_;
    QPushButton *notesBtn_, *now_, *later_;
    QPointer<QDialog> notesDlg_;
    QString version_;         // la ofrecida; vacia: ninguna
    QString notes_;           // sus novedades (Markdown)
    bool installable_ = false;
    bool dismissed_ = false;  // Actualizar, Descargar o Mas tarde, con esta version
    bool racing_ = false, fullScreen_ = false;
};
