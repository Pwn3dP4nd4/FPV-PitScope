#include "video_mosaic.h"

#include "mosaic_layout.h"

VideoMosaic::VideoMosaic(QWidget *parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void VideoMosaic::setViews(const QList<QWidget *> &views) {
    for (const QPointer<QWidget> &v : views_)
        if (v && !views.contains(v.data())) v->hide();
    views_.clear();
    for (QWidget *v : views) {
        if (v->parentWidget() != this) v->setParent(this);
        v->setMinimumSize(0, 0);  // el minimo es el de la zona (setMinimumSize)
        views_ << v;
    }
    place();
    for (QWidget *v : views) v->show();
}

void VideoMosaic::setAspect(double aspect) {
    aspect_ = aspect;
    place();
}

void VideoMosaic::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    place();
}

void VideoMosaic::place() {
    const QVector<QRect> cells = mosaic::cells(int(views_.size()), size(), aspect_, kGap);
    for (int i = 0; i < views_.size(); ++i)
        if (views_[i]) views_[i]->setGeometry(cells[i]);
}
