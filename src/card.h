#pragma once
#include <QWidget>

class QLabel;

// Lo que da jerarquia a las paginas de los analizadores: el titulo de la pagina y las tarjetas. Pintan con la
// paleta, asi que siguen al tema.
class Card : public QWidget {
    Q_OBJECT
public:
    // Neutral: un bloque mas. Accent: lo que hay que mirar primero. El resto, un resultado con su color.
    enum class Tone { Neutral, Accent, Good, Warn, Bad };
    explicit Card(Tone tone = Tone::Neutral, QWidget *parent = nullptr);
    void setTone(Tone tone);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    Tone tone_;
};

// Un texto mas grande que el normal (scale) y en negrita
QLabel *makeHeading(double scale);
inline constexpr double kPageTitle = 1.5, kResult = 1.3, kCardTitle = 1.0;
