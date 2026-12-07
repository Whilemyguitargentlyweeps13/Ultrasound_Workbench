#pragma once
#include <QMainWindow>
#include <QFutureWatcher>
#include <QProcess>
#include <QRect>
#include <memory>
#include <limits>
#include <vector>
#include "../dsp/Types.h"
#include "../dsp/BeamformerEngine.h"
#include "../dsp/ScanConverter.h"
#include "../io/DatasetLoader.h"

class QLabel; class QSpinBox; class QVBoxLayout; class QGridLayout; class QWidget; class QTableWidget; class QComboBox; class QPushButton; class QTabWidget; class QProgressBar; class QSplitter;
namespace uswb {
class UltrasoundDisplayWidget; class PlotWidget;
struct ComparisonRow { int speed=1540; double cystContrast=std::numeric_limits<double>::quiet_NaN(),cnr=-1,gcnr=-1,snr=-1,ncc=-1,gradient=0,fwhm=0,phase=-1; double runtimeMs=0; };
struct SpeedImage { int speed=1540; GrayImage image; };
struct ComparisonResult { std::vector<ComparisonRow> rows; std::vector<SpeedImage> images; };
class MainWindow final : public QMainWindow {
    Q_OBJECT
public: explicit MainWindow(QWidget* parent=nullptr);
private:
    void importNpz(); void loadBinary(const QString&); void makeCandidateSelectors(); void measure(); void exportCsv(); void updateRois(const QRect&); void showImage();
    RfData rf_; IqData iq_; BeamformerEngine beamformer_; ScanConverter scanConverter_; QString sourcePath_,tempRfPath_; QProcess* importer_=nullptr;
    UltrasoundDisplayWidget* image_=nullptr; PlotWidget* plot_=nullptr; QTabWidget* pages_=nullptr; QVBoxLayout* slidersLayout_=nullptr; QSplitter* galleryRows_=nullptr; QWidget* galleryContent_=nullptr; QLabel* gallerySummary_=nullptr; QLabel* roiStatus_=nullptr; QTableWidget* table_=nullptr; QComboBox* metricChoice_=nullptr; QSpinBox* count_=nullptr; QPushButton* measureButton_=nullptr; QLabel* status_=nullptr; QLabel* importSummary_=nullptr; QLabel* resultsSummary_=nullptr; QProgressBar* progress_=nullptr; std::vector<QSpinBox*> candidateSelectors_;
    QRect targetRoi_,backgroundRoi_; int roiStep_=0; std::vector<ComparisonRow> rows_; QFutureWatcher<GrayImage> imageWatcher_; QFutureWatcher<ComparisonResult> measureWatcher_;
};
}
