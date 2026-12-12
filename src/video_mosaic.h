#pragma once
#include <QList>
#include <QPointer>
#include <QWidget>

// La zona del video con varias imagenes a la vez (Ver > Mosaico): las coloca con mosaic::cells (src/mosaic_layout.h)
// al cambiar de tamano. Con una sola, ocupa toda la zona, como sin mosaico. No es un layout de Qt a proposito: el
// tamano minimo de cada imagen no suma (cuatro imagenes no obligan a una ventana cuatro veces mayor); el minimo es el
// de la zona (setMinimumSize).
class VideoMosaic : public QWidget {
    Q_OBJECT
public:
    explicit VideoMosaic(QWidget *parent = nullptr);
    // las imagenes, en orden de lectura: pasan a ser hijas de esta zona y se muestran; las que estaban y ya no, se
    // esconden (quien las creo decide si las borra)
    void setViews(const QList<QWidget *> &views);
    void setAspect(double aspect);  // ancho / alto de cada imagen, para elegir las columnas

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    void place();
    static constexpr int kGap = 4;
    QList<QPointer<QWidget>> views_;
    double aspect_ = 4.0 / 3.0;
};
