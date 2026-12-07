#pragma once
#include <QWidget>
#include <QImage>
#include <QPropertyAnimation>
#include <QGraphicsOpacityEffect>
#include <QRect>
#include "../dsp/Types.h"
class QMouseEvent;
namespace uswb {
class UltrasoundDisplayWidget : public QWidget {
    Q_OBJECT
public:
    explicit UltrasoundDisplayWidget(QWidget* parent=nullptr);
    void setImage(const GrayImage& image);
    void setGradientMapEnabled(bool enabled);
    void setRois(const QRect& cyst, const QRect& background);
    void setRoiSelectionEnabled(bool enabled, bool selectingCyst);
signals:
    void roiSelected(const QRect& imageRect);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
private:
    QImage image_;
    QImage gradientMap_;
    QGraphicsOpacityEffect* opacity_=nullptr;
    QPropertyAnimation* fade_=nullptr;
    QRect cystRoi_,backgroundRoi_,dragRect_;
    QPoint dragStart_;
    bool roiSelectionEnabled_=false,selectingCyst_=true,dragging_=false;
    bool gradientMapEnabled_=false;
};
}
