#pragma once
#include <QWidget>
#include <vector>
namespace uswb {
class PlotWidget : public QWidget {
    Q_OBJECT
public:
    explicit PlotWidget(QWidget* parent=nullptr);
    void setSeries(const std::vector<double>& x,const std::vector<double>& y,int selected=-1,const QString& title={});
protected:
    void paintEvent(QPaintEvent*) override;
private:
    std::vector<double> x_,y_;
    int selected_=-1;
    QString title_;
};
}
