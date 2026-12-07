# Ultrasound Workbench — Complete Source and Processing Guide

This document gathers the current C++ application source, headers, the EPFL NPZ conversion helper, the build files, and the in-vitro beamforming settings into one readable reference. Each section identifies the original relative path, explains the file’s role, and then reproduces its current contents.

## Processing flow at a glance

1. The user selects one NPZ acquisition in the Import page.
2. The Qt application invokes tools/convert_epfl_npz.py, passing acquisition defaults and the dataset steering-angle file.
3. The helper reads the NPZ data array, normalizes its axis order to transmissions × samples × receive channels, and writes the app’s USRF2 intermediate file.
4. DatasetLoader reads that file and fills the acquisition structure.
5. BeamformerEngine reconstructs the fixed 1540 m/s reference and each distinct candidate speed. The assumed speed changes the transmit and receive travel-time delays used to align channel samples before summation.
6. The envelope and scan-conversion stages prepare images for display.
7. The UI applies the same selected regions to the reconstructions and computes image/ROI measurements, then presents a table, plot, image comparison, and CSV export.

## Interpretation and limits to keep in mind

- A speed sweep tests alternative reconstruction assumptions on the same recorded channel data; it does not change the original acquisition.
- ROI-based contrast, CNR, generalized CNR, and SNR depend on where the user marks target and background. Results are only meaningful when those regions match a known target and suitable background.
- The current SNR implementation is an image-region statistic, not a separately measured scanner/electronics noise figure. The current lateral FWHM is an image-derived estimate and should not be called a calibrated resolution result without a known point target and verified spatial scale.
- The current phase-coherence calculation depends on the beamformer’s available channel phasors. N/A can indicate that the chosen input path or reconstruction does not provide a valid phase-coherence value.
- If generalized CNR is exactly 1 for many inputs, inspect the implementation and ROI samples: 1 is the mathematical upper bound and can also signal degenerate or non-overlapping sampled distributions.
- The converter assumes the NPZ key data and a plane-wave acquisition layout; it does not infer every acquisition parameter from arbitrary NPZ files.
- The application currently provides converter defaults such as 27.7777778 MHz sample rate, 7.3 MHz center frequency, 0.2 mm pitch, and 1540 m/s. The YAML and NPY files alongside the dataset are relevant references, but timing and array assumptions should be checked against the exact acquisition before using measurements as research evidence.

## src/main.cpp

Application entry point. It initializes Qt, creates the main window, and starts the event loop.

````cpp
#include "ui/MainWindow.h"
#include <QApplication>
#include <QPalette>
#include <QColor>
int main(int argc,char** argv){QApplication app(argc,argv);QApplication::setStyle("Fusion");QPalette p;p.setColor(QPalette::Window,QColor("#f5f5f7"));p.setColor(QPalette::WindowText,QColor("#1d1d1f"));p.setColor(QPalette::Base,Qt::white);p.setColor(QPalette::AlternateBase,QColor("#f8f8fa"));p.setColor(QPalette::Text,QColor("#1d1d1f"));p.setColor(QPalette::Button,Qt::white);p.setColor(QPalette::ButtonText,QColor("#1d1d1f"));p.setColor(QPalette::Highlight,QColor("#dbe7ff"));p.setColor(QPalette::HighlightedText,QColor("#1d1d1f"));p.setColor(QPalette::Disabled,QPalette::Text,QColor("#9a9aa0"));app.setPalette(p);uswb::MainWindow window;window.show();return app.exec();}
````

## src/dsp/Types.h

Shared data structures and enums used across the loader, beamformer, image display, and measurement pipeline.

````cpp
#pragma once
#include <cstdint>
#include <vector>
#include <string>

namespace uswb {
struct Geometry {
    int channels = 128;
    double pitchM = 0.0003;
    double centerFrequencyHz = 5.0e6;
    double samplingRateHz = 20.832e6;
    double soundSpeedMps = 1540.0;
};
struct RfData {
    Geometry geometry;
    std::size_t samplesPerChannel = 0;
    std::size_t transmissionCount = 1;
    std::vector<float> transmitAnglesRad{0.0f};
    // Transmission-major sample-major layout: [tx][sample][channel].
    std::vector<std::int16_t> samples;
    bool valid() const { return geometry.channels > 0 && samplesPerChannel > 0 && transmissionCount > 0 && samples.size() == samplesPerChannel * static_cast<std::size_t>(geometry.channels) * transmissionCount && (transmitAnglesRad.empty() || transmitAnglesRad.size() == transmissionCount); }
};
struct IqSample { std::int16_t i = 0, q = 0; };
struct IqData {
    Geometry geometry;
    std::size_t samplesPerChannel = 0;
    std::size_t transmissionCount = 1;
    std::vector<float> transmitAnglesRad{0.0f};
    std::vector<float> initialTimesSec{0.0f};
    // Transmission-major channel-major layout: [tx][channel][sample].
    std::vector<IqSample> samples;
    bool valid() const { return samplesPerChannel && geometry.channels > 0 && transmissionCount > 0 && samples.size() == samplesPerChannel * static_cast<std::size_t>(geometry.channels) * transmissionCount && (transmitAnglesRad.empty() || transmitAnglesRad.size() == transmissionCount) && (initialTimesSec.empty() || initialTimesSec.size() == transmissionCount); }
    const IqSample* channel(int c, std::size_t tx = 0) const { return samples.data() + (tx * static_cast<std::size_t>(geometry.channels) + static_cast<std::size_t>(c)) * samplesPerChannel; }
};
using BeamLines = std::vector<std::vector<IqSample>>; // one line per lateral position
struct GrayImage { int width = 0, height = 0; std::vector<std::uint8_t> pixels; };
}
````

## src/dsp/BeamformerEngine.h

Public interface for delay-and-sum reconstruction and the associated beamforming settings.

````cpp
#pragma once
#include "Types.h"

namespace uswb {
class BeamformerEngine {
public:
    IqData demodulate(const RfData& rf) const;
    // Optionally returns the mean phase coherence factor (0..1) over the beamformed grid.
    BeamLines beamform(const IqData& iq, int lines, double soundSpeedMps, double fNumber = 1.5,
                       double* meanPhaseCoherence = nullptr) const;
};
}
````

## src/dsp/BeamformerEngine.cpp

Core signal-processing implementation. It handles IQ demodulation, element/angle delays, interpolation, receive aperture weighting, and optional phase coherence.

````cpp
#include "BeamformerEngine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace uswb {
namespace {
const std::array<std::pair<std::int16_t,std::int16_t>,256>& phaseTable() {
    static const auto table=[] { std::array<std::pair<std::int16_t,std::int16_t>,256> t{}; for(int i=0;i<256;++i){const double a=2*3.14159265358979323846*i/256;t[i]={static_cast<std::int16_t>(std::lround(std::cos(a)*32767)),static_cast<std::int16_t>(std::lround(std::sin(a)*32767))};}return t;}();return table;
}
const std::array<std::int16_t,256>& hammingTable() {
    static const auto table=[] { std::array<std::int16_t,256> t{};for(int i=0;i<256;++i)t[i]=static_cast<std::int16_t>(std::lround((0.54-0.46*std::cos(2*3.14159265358979323846*i/255))*32767));return t;}();return table;
}
}
IqData BeamformerEngine::demodulate(const RfData& rf) const {
    IqData out; out.geometry = rf.geometry;out.transmissionCount=rf.transmissionCount;out.transmitAnglesRad=rf.transmitAnglesRad;out.initialTimesSec.assign(rf.transmissionCount,0.0f);
    if (!rf.valid()) return out;
    out.samplesPerChannel = (rf.samplesPerChannel + 3) / 4;
    out.samples.resize(out.samplesPerChannel * static_cast<std::size_t>(rf.geometry.channels)*rf.transmissionCount);
    constexpr int taps = 17; // symmetric low-pass FIR after quadrature mixing
    std::array<double,taps> h{}; double sum = 0.0;
    for (int k=0;k<taps;++k) { const double x=k-(taps-1)/2.0; const double sinc=x==0?0.25:std::sin(0.25*3.141592653589793*x)/(3.141592653589793*x); const double win=0.54-0.46*std::cos(2*3.141592653589793*k/(taps-1)); h[k]=sinc*win; sum+=h[k]; }
    for (auto& v:h) v/=sum;
    // Carrier oscillators are invariant across channels. Precompute once instead
    // of evaluating two transcendental functions for every FIR tap and channel.
    std::vector<double> carrierI(rf.samplesPerChannel),carrierQ(rf.samplesPerChannel);
    const double phaseStep=2*3.141592653589793*rf.geometry.centerFrequencyHz/rf.geometry.samplingRateHz;
    for(std::size_t n=0;n<rf.samplesPerChannel;++n){const double phase=std::remainder(phaseStep*static_cast<double>(n),2*3.141592653589793);carrierI[n]=std::cos(phase);carrierQ[n]=std::sin(phase);}
    for(std::size_t tx=0;tx<rf.transmissionCount;++tx) for (int c=0;c<rf.geometry.channels;++c) {
        for (std::size_t o=0;o<out.samplesPerChannel;++o) {
            const std::size_t n=o*4; double iv=0,qv=0;
            for (int k=0;k<taps;++k) {
                const auto idx=static_cast<std::ptrdiff_t>(n)+k-(taps-1)/2;
                if (idx<0 || static_cast<std::size_t>(idx)>=rf.samplesPerChannel) continue;
                const double s=rf.samples[(tx*rf.samplesPerChannel+static_cast<std::size_t>(idx))*rf.geometry.channels+c];
                iv += h[k]*s*carrierI[static_cast<std::size_t>(idx)]; qv -= h[k]*s*carrierQ[static_cast<std::size_t>(idx)];
            }
            out.samples[(tx*static_cast<std::size_t>(rf.geometry.channels)+static_cast<std::size_t>(c))*out.samplesPerChannel+o] = {static_cast<std::int16_t>(std::clamp(std::lround(iv),-32768L,32767L)),static_cast<std::int16_t>(std::clamp(std::lround(qv),-32768L,32767L))};
        }
    }
    out.geometry.samplingRateHz /= 4.0; return out;
}

BeamLines BeamformerEngine::beamform(const IqData& iq, int lines, double speed, double fNumber,
                                     double* meanPhaseCoherence) const {
    if (meanPhaseCoherence) *meanPhaseCoherence = -1.0;
    BeamLines out; if(!iq.valid() || lines<1 || speed<1300 || speed>1800) return out;
    double coherenceTotal=0.0; std::size_t coherencePixels=0;
    out.resize(static_cast<std::size_t>(lines));
    const double center=(iq.geometry.channels-1)*0.5;
    std::vector<double> sinAngle(iq.transmissionCount),cosAngle(iq.transmissionCount);
    for(std::size_t tx=0;tx<iq.transmissionCount;++tx){const double a=iq.transmitAnglesRad.empty()?0.0:iq.transmitAnglesRad[tx];sinAngle[tx]=std::sin(a);cosAngle[tx]=std::cos(a);}
    for(int l=0;l<lines;++l) {
        const double x=(lines==1?0.5:static_cast<double>(l)/(lines-1)-0.5)*(iq.geometry.channels-1)*iq.geometry.pitchM;
        auto& line=out[static_cast<std::size_t>(l)]; line.resize(iq.samplesPerChannel);
        std::vector<double> dx(static_cast<std::size_t>(iq.geometry.channels)),dx2(dx.size());
        for(int c=0;c<iq.geometry.channels;++c){dx[c]=x-(c-center)*iq.geometry.pitchM;dx2[c]=dx[c]*dx[c];}
        for(std::size_t d=0;d<iq.samplesPerChannel;++d) {
            const bool samplePhase=(meanPhaseCoherence!=nullptr)&&(l%4==0)&&(d%4==0);
            const double z=std::max(1e-5, d*speed/iq.geometry.samplingRateHz/2.0);
            const double aperture=std::max(iq.geometry.pitchM, z/std::max(0.5,2*fNumber));
            long double ai=0,aq=0,weights=0,phaseI=0,phaseQ=0; std::size_t phaseCount=0;
            // Receive geometry, square roots and apodization are computed once
            // per channel/depth, then reused across all plane-wave events.
            for(int c=0;c<iq.geometry.channels;++c){
                const double lateral=dx[static_cast<std::size_t>(c)];
                if(std::abs(lateral)>aperture*0.5)continue;
                const double rxDistance=std::sqrt(z*z+dx2[static_cast<std::size_t>(c)]);
                const double norm=lateral/(aperture*0.5);
                const int wiIndex=std::clamp(static_cast<int>(std::lround((norm+1.0)*127.5)),0,255);
                const double wi=hammingTable()[static_cast<std::size_t>(wiIndex)];
                for(std::size_t tx=0;tx<iq.transmissionCount;++tx){
                    const double txDistance=std::max(0.0,x*sinAngle[tx]+z*cosAngle[tx]);
                    const double t0=iq.initialTimesSec.empty()?0.0:iq.initialTimesSec[tx];
                    const double sample=(txDistance+rxDistance)*iq.geometry.samplingRateHz/speed-t0*iq.geometry.samplingRateHz;
                    if(sample<0||sample>=static_cast<double>(iq.samplesPerChannel-1))continue;
                    const auto i0=static_cast<std::size_t>(sample);const double frac=sample-i0;
                    const auto* channel=iq.channel(c,tx);const auto a=channel[i0],b=channel[i0+1];
                    const double si=a.i*(1-frac)+b.i*frac, sq=a.q*(1-frac)+b.q*frac;
                    ai+=si*wi; aq+=sq*wi; weights+=wi;
                    if(samplePhase){const double magnitude=std::hypot(si,sq);if(magnitude>1e-9){phaseI+=si/magnitude;phaseQ+=sq/magnitude;++phaseCount;}}
                }
            }
            if(weights>0){ai/=weights;aq/=weights;}
            line[d]={static_cast<std::int16_t>(std::clamp<std::int64_t>(ai,-32768,32767)),static_cast<std::int16_t>(std::clamp<std::int64_t>(aq,-32768,32767))};
            if(samplePhase&&phaseCount){coherenceTotal+=std::hypot(static_cast<double>(phaseI),static_cast<double>(phaseQ))/phaseCount;++coherencePixels;}
        }
    }
    if(meanPhaseCoherence&&coherencePixels)*meanPhaseCoherence=coherenceTotal/coherencePixels;
    return out;
}
}
````

## src/dsp/EnvelopeDetector.h

Interface for converting beamformed complex IQ samples into displayable envelope and log-compressed values.

````cpp
#pragma once
#include "Types.h"
namespace uswb {
class EnvelopeDetector { public: std::vector<std::uint8_t> detect(const std::vector<IqSample>& line, double dynamicRangeDb=60.0) const; };
}
````

## src/dsp/EnvelopeDetector.cpp

Computes an IQ magnitude envelope and maps it into a log-compressed image range for visualization.

````cpp
#include "EnvelopeDetector.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace uswb {
namespace {
const std::array<std::array<std::uint8_t,65536>,41>& logTables(){
    static const auto tables=[] {std::array<std::array<std::uint8_t,65536>,41> t{};for(int r=30;r<=70;++r){const double floor=std::pow(10.0,-r/20.0);for(std::size_t n=0;n<65536;++n){const double ratio=std::max(floor,static_cast<double>(n)/65535.0);const double db=20*std::log10(ratio);t[static_cast<std::size_t>(r-30)][n]=static_cast<std::uint8_t>(std::clamp(std::lround((db+r)*255/r),0L,255L));}}return t;}();return tables;
}
}
std::vector<std::uint8_t> EnvelopeDetector::detect(const std::vector<IqSample>& line,double range) const {
    const int dr=std::clamp(static_cast<int>(std::lround(range)),30,70);std::uint32_t peak=1;
    for(const auto& s:line){const auto a=static_cast<std::uint32_t>(std::abs(static_cast<int>(s.i))),b=static_cast<std::uint32_t>(std::abs(static_cast<int>(s.q)));peak=std::max(peak,std::max(a,b)+(3*std::min(a,b))/8);}
    std::vector<std::uint8_t> out(line.size());const auto& lut=logTables()[static_cast<std::size_t>(dr-30)];
    for(std::size_t n=0;n<line.size();++n){const auto a=static_cast<std::uint32_t>(std::abs(static_cast<int>(line[n].i))),b=static_cast<std::uint32_t>(std::abs(static_cast<int>(line[n].q)));const auto env=std::max(a,b)+(3*std::min(a,b))/8;const auto index=static_cast<std::size_t>(std::min<std::uint64_t>(65535,(static_cast<std::uint64_t>(env)*65535+peak/2)/peak));out[n]=lut[index];}
    return out;
}
}
````

## src/dsp/ScanConverter.h

Interface for converting the beamformer grid into a Cartesian image grid.

````cpp
#pragma once
#include "Types.h"
namespace uswb { class ScanConverter { public: GrayImage convert(const BeamLines& beams,int width=512,int height=512,double dynamicRangeDb=60) const; }; }
````

## src/dsp/ScanConverter.cpp

Resamples the beamformed image using bilinear interpolation for display.

````cpp
#include "ScanConverter.h"
#include "EnvelopeDetector.h"
#include <algorithm>
namespace uswb {
GrayImage ScanConverter::convert(const BeamLines& beams,int w,int h,double dr) const {
    GrayImage out; if(beams.empty()||w<1||h<1)return out; out.width=w;out.height=h;out.pixels.assign(static_cast<std::size_t>(w)*h,0);
    EnvelopeDetector detector; std::vector<std::vector<std::uint8_t>> lines;lines.reserve(beams.size());for(const auto& b:beams)lines.push_back(detector.detect(b,dr));
    for(int y=0;y<h;++y) { const double yd=static_cast<double>(y)*(lines[0].size()-1)/std::max(1,h-1); const auto y0=static_cast<std::size_t>(yd),y1=std::min(y0+1,lines[0].size()-1); const double fy=yd-y0;
        for(int x=0;x<w;++x) { const double xd=static_cast<double>(x)*(lines.size()-1)/std::max(1,w-1);const auto x0=static_cast<std::size_t>(xd),x1=std::min(x0+1,lines.size()-1);const double fx=xd-x0;
            const double a=lines[x0][y0]*(1-fy)+lines[x0][y1]*fy,b=lines[x1][y0]*(1-fy)+lines[x1][y1]*fy;out.pixels[static_cast<std::size_t>(y)*w+x]=static_cast<std::uint8_t>(a*(1-fx)+b*fx);
        }
    }return out;
}
}
````

## src/io/DatasetLoader.h

Public data-loading interface and metadata contract for supported acquisition files.

````cpp
#pragma once
#include "../dsp/Types.h"
#include <string>
namespace uswb {
struct LoadResult { RfData data; IqData iq; bool isIq=false; std::string error; explicit operator bool() const { return isIq ? iq.valid() : data.valid(); } };
class DatasetLoader { public: LoadResult load(const std::string& path) const; };
}
````

## src/io/DatasetLoader.cpp

Reads the workbench RF/IQ containers and supported HDF5 inputs. The Python helper converts EPFL NPZ into the app-readable container before loading.

````cpp
#include "DatasetLoader.h"
#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>
#ifdef USWB_WITH_HDF5
#include <H5Cpp.h>
#endif

namespace uswb {
namespace {
constexpr char kUsrf2Magic[8] = {'U','S','R','F','2','\0','\0','\0'};
constexpr char kUsiq2Magic[8] = {'U','S','I','Q','2','\0','\0','\0'};
constexpr char kLegacyMagic[8] = {'U','S','R','F','1','2','8','\0'};
bool readUsiq2(std::ifstream& in,IqData& data,std::string& error){
    std::uint32_t channels=0,samples=0,tx=0;float fs=0,fc=0,pitch=0,speed=0;
    in.read(reinterpret_cast<char*>(&channels),4);in.read(reinterpret_cast<char*>(&samples),4);in.read(reinterpret_cast<char*>(&tx),4);in.read(reinterpret_cast<char*>(&fs),4);in.read(reinterpret_cast<char*>(&fc),4);in.read(reinterpret_cast<char*>(&pitch),4);in.read(reinterpret_cast<char*>(&speed),4);
    if(!in||channels<1||channels>1024||samples<1||tx<1||tx>10000||!std::isfinite(fs)||fs<1e5f||fs>100e6f||!std::isfinite(fc)||fc<1e5f||fc>30e6f||!std::isfinite(pitch)||pitch<=0||!std::isfinite(speed)||speed<1000||speed>2500||static_cast<std::uint64_t>(channels)*samples*tx>std::numeric_limits<std::size_t>::max()/sizeof(IqSample)){error="Invalid USIQ2 header.";return false;}
    data.geometry.channels=channels;data.geometry.samplingRateHz=fs;data.geometry.centerFrequencyHz=fc;data.geometry.pitchM=pitch;data.geometry.soundSpeedMps=speed;data.samplesPerChannel=samples;data.transmissionCount=tx;data.transmitAnglesRad.resize(tx);data.initialTimesSec.resize(tx);
    in.read(reinterpret_cast<char*>(data.transmitAnglesRad.data()),tx*sizeof(float));in.read(reinterpret_cast<char*>(data.initialTimesSec.data()),tx*sizeof(float));
    const auto count=static_cast<std::size_t>(channels)*samples*tx;data.samples.resize(count);
    // USIQ2 payload is [tx][sample][channel][I,Q]; IqData is [tx][channel][sample].
    for(std::size_t t=0;t<tx;++t)for(std::size_t s=0;s<samples;++s)for(std::size_t c=0;c<channels;++c){IqSample q;in.read(reinterpret_cast<char*>(&q),sizeof(q));if(!in){data={};error="USIQ2 file is truncated.";return false;}data.samples[(t*channels+c)*samples+s]=q;}
    char extra=0;if(in.read(&extra,1)){data={};error="USIQ2 file has trailing data; file may be corrupt.";return false;}if(!data.valid()){data={};error="Invalid USIQ2 payload.";return false;}return true;
}
bool readUsrf2(std::ifstream& in, RfData& data, std::string& error) {
    std::uint32_t channels=0, samples=0, tx=0;
    float fs=0,fc=0,pitch=0,speed=0;
    in.read(reinterpret_cast<char*>(&channels),4);in.read(reinterpret_cast<char*>(&samples),4);in.read(reinterpret_cast<char*>(&tx),4);
    in.read(reinterpret_cast<char*>(&fs),4);in.read(reinterpret_cast<char*>(&fc),4);in.read(reinterpret_cast<char*>(&pitch),4);in.read(reinterpret_cast<char*>(&speed),4);
    if(!in||channels<1||channels>1024||samples<1||tx<1||tx>10000||
       !std::isfinite(fs)||fs<1e6f||fs>100e6f||!std::isfinite(fc)||fc<1e5f||fc>30e6f||
       !std::isfinite(pitch)||pitch<=0||!std::isfinite(speed)||speed<1000||speed>2500||
       static_cast<std::uint64_t>(channels)*samples*tx>std::numeric_limits<std::size_t>::max()/sizeof(std::int16_t)) {
        error="Invalid USRF2 header.";return false;
    }
    data.geometry.channels=static_cast<int>(channels);data.geometry.samplingRateHz=fs;data.geometry.centerFrequencyHz=fc;data.geometry.pitchM=pitch;data.geometry.soundSpeedMps=speed;
    data.samplesPerChannel=samples;data.transmissionCount=tx;data.transmitAnglesRad.resize(tx);
    in.read(reinterpret_cast<char*>(data.transmitAnglesRad.data()),static_cast<std::streamsize>(tx*sizeof(float)));
    const auto count=static_cast<std::size_t>(channels)*samples*tx;data.samples.resize(count);
    in.read(reinterpret_cast<char*>(data.samples.data()),static_cast<std::streamsize>(count*sizeof(std::int16_t)));
    if(!in){data={};error="USRF2 file is truncated.";return false;}
    char extra=0;if(in.read(&extra,1)){data={};error="USRF2 file has trailing data; file may be corrupt.";return false;}
    if(!data.valid()){data={};error="Invalid USRF2 payload or transmit-angle count.";return false;}
    return true;
}
}

LoadResult DatasetLoader::load(const std::string& path) const {
    LoadResult r;
    if(path.size()>=3 && path.substr(path.size()-3)==".h5" || path.size()>=5 && path.substr(path.size()-5)==".hdf5") {
#ifdef USWB_WITH_HDF5
        try {
            H5::H5File f(path,H5F_ACC_RDONLY);H5::DataSet ds;bool found=false;
            const char* names[]={"/US/US_DATASET0000/data/real","/rf","/data","/channel_data","/dataset"};
            for(const auto* n:names)try{ds=f.openDataSet(n);found=true;break;}catch(...){}
            if(!found){r.error="HDF5 file has no supported RF dataset. PICMUS expects /US/US_DATASET0000/data/real; otherwise use the converter.";return r;}
            H5::DataSpace sp=ds.getSpace();const int nd=sp.getSimpleExtentNdims();if(nd!=2&&nd!=3){r.error="RF HDF5 dataset must have 2 dimensions (samples × channels) or 3 (transmissions × channels × samples).";return r;}
            hsize_t dims[3]={1,0,0};sp.getSimpleExtentDims(dims);std::size_t tx=nd==3?dims[0]:1,channels=0,samples=0;
            if(nd==2){if(dims[1]<=1024){channels=dims[1];samples=dims[0];}else{channels=dims[0];samples=dims[1];}}
            else if(dims[1]<=1024){channels=dims[1];samples=dims[2];}else if(dims[2]<=1024){channels=dims[2];samples=dims[1];}
            if(channels<1||channels>1024||samples<1||tx<1||static_cast<std::uint64_t>(channels)*samples*tx>std::numeric_limits<std::size_t>::max()/sizeof(std::int16_t)){r.error="Unsupported HDF5 RF dimensions.";return r;}
            std::vector<float> raw(tx*channels*samples);ds.read(raw.data(),H5::PredType::NATIVE_FLOAT);
            r.data.geometry.channels=static_cast<int>(channels);r.data.samplesPerChannel=samples;r.data.transmissionCount=tx;r.data.transmitAnglesRad.resize(tx);
            r.data.samples.resize(tx*channels*samples);
            // HDF5 PICMUS layout [tx, channel, sample]; normalize to [tx, sample, channel].
            for(std::size_t t=0;t<tx;++t)for(std::size_t s=0;s<samples;++s)for(std::size_t c=0;c<channels;++c){const auto src=nd==3?(dims[1]==channels?(t*channels+c)*samples+s:(t*samples+s)*channels+c):(dims[1]==channels?s*channels+c:c*samples+s);const double v=raw[src];r.data.samples[(t*samples+s)*channels+c]=static_cast<std::int16_t>(std::clamp(std::lround(v*(std::abs(v)<=1?32767.0:1.0)),-32768L,32767L));}
            for(std::size_t t=0;t<tx;++t)r.data.transmitAnglesRad[t]=tx==1?0.0f:static_cast<float>(-0.27925268+0.55850536*t/(tx-1));
            r.data.geometry.samplingRateHz=20.832e6;r.data.geometry.centerFrequencyHz=5.2e6;
            return r;
        }catch(const std::exception&e){r.error=std::string("HDF5 read failed: ")+e.what();return r;}
#else
        r.error="This app build cannot open HDF5 directly. Convert the complete HDF5 file to USRF2 using tools/convert_hdf5_rf.py.";return r;
#endif
    }
    std::ifstream in(path,std::ios::binary);if(!in){r.error="Cannot open input file.";return r;}
    char magic[8]{};in.read(magic,8);
    if(in&&std::equal(magic,magic+8,kUsiq2Magic)){r.isIq=true;if(!readUsiq2(in,r.iq,r.error))return r;return r;}
    if(in&&std::equal(magic,magic+8,kUsrf2Magic)){if(!readUsrf2(in,r.data,r.error))return r;return r;}
    if(in&&std::equal(magic,magic+8,kLegacyMagic)){
        std::uint32_t count=0;float fs=0,fc=0;in.read(reinterpret_cast<char*>(&count),4);in.read(reinterpret_cast<char*>(&fs),4);in.read(reinterpret_cast<char*>(&fc),4);
        if(!in||!count||count>std::numeric_limits<std::size_t>::max()/128||fs<1e6f||fs>100e6f||fc<1e5f||fc>30e6f){r.error="Invalid legacy USRF128 header.";return r;}
        r.data.samplesPerChannel=count;r.data.geometry.samplingRateHz=fs;r.data.geometry.centerFrequencyHz=fc;r.data.samples.resize(static_cast<std::size_t>(count)*128);in.read(reinterpret_cast<char*>(r.data.samples.data()),static_cast<std::streamsize>(r.data.samples.size()*sizeof(std::int16_t)));
        if(!in){r.data={};r.error="Legacy RF binary file is truncated.";}return r;
    }
    in.clear();in.seekg(0,std::ios::end);const auto bytes=in.tellg();if(bytes<=0||bytes%static_cast<std::streamoff>(128*sizeof(std::int16_t))!=0){r.error="Unsupported binary file. Use USRF2 or legacy 128-channel RF.";return r;}
    in.seekg(0);r.data.samplesPerChannel=static_cast<std::size_t>(bytes/(128*sizeof(std::int16_t)));r.data.samples.resize(r.data.samplesPerChannel*128);in.read(reinterpret_cast<char*>(r.data.samples.data()),bytes);if(!in){r.data={};r.error="Could not read complete RF binary data.";}return r;
}
}
````

## src/ui/MainWindow.h

Declares the main application window, its pages, controls, state, and signal/slot handlers.

````cpp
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
````

## src/ui/MainWindow.cpp

Implements the end-to-end desktop workflow: importing one acquisition, reconstructing 1540 m/s and candidate speeds, drawing ROIs, calculating metrics, showing comparison/results pages, and exporting CSV.

````cpp
#include "MainWindow.h"
#include "UltrasoundDisplayWidget.h"
#include "PlotWidget.h"
#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QProcessEnvironment>
#include <QMessageBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QComboBox>
#include <QSaveFile>
#include <QTextStream>
#include <QStatusBar>
#include <QFutureWatcher>
#include <QProgressBar>
#include <QElapsedTimer>
#include <QScrollArea>
#include <QSplitter>
#include <QSplitterHandle>
#include <QPainter>
#include <QColor>
#include <QSignalBlocker>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <set>

namespace uswb {
namespace {
double gray(const GrayImage& im,int x,int y){x=std::clamp(x,0,im.width-1);y=std::clamp(y,0,im.height-1);return im.pixels[static_cast<std::size_t>(y)*im.width+x]/255.0;}
double linearEnvelope(double logPixel){return std::pow(10.0,(logPixel-1.0)*3.0);} // invert the 60 dB log display mapping
std::vector<double> roiValues(const GrayImage& im,const QRect& r){std::vector<double> v;if(im.width<1||im.height<1||r.isNull())return v;auto a=r.intersected(QRect(0,0,im.width,im.height));if(a.isEmpty())return v;v.reserve(static_cast<std::size_t>(a.width())*a.height());for(int y=a.top();y<=a.bottom();++y)for(int x=a.left();x<=a.right();++x)v.push_back(linearEnvelope(gray(im,x,y)));return v;}
double mean(const std::vector<double>&v){if(v.empty())return 0;double s=0;for(double x:v)s+=x;return s/v.size();}
double sd(const std::vector<double>&v){if(v.size()<2)return 0;double m=mean(v),s=0;for(double x:v)s+=(x-m)*(x-m);return std::sqrt(s/(v.size()-1));}
double generalizedCnr(const std::vector<double>&a,const std::vector<double>&b){if(a.empty()||b.empty())return -1;constexpr int bins=128;constexpr int radius=5;constexpr double sigma=1.6;std::array<double,bins> ha{},hb{},wa{},wb{};for(double x:a)ha[std::clamp(static_cast<int>(x*bins),0,bins-1)]+=1.0/a.size();for(double x:b)hb[std::clamp(static_cast<int>(x*bins),0,bins-1)]+=1.0/b.size();for(int i=0;i<bins;++i)for(int d=-radius;d<=radius;++d){const int j=std::clamp(i+d,0,bins-1);const double w=std::exp(-0.5*d*d/(sigma*sigma));wa[i]+=ha[j]*w;wb[i]+=hb[j]*w;}double suma=std::accumulate(wa.begin(),wa.end(),0.0),sumb=std::accumulate(wb.begin(),wb.end(),0.0),overlap=0;for(int i=0;i<bins;++i)overlap+=std::min(wa[i]/suma,wb[i]/sumb);return std::clamp(1.0-overlap,0.0,1.0);}
double correlation(const GrayImage&a,const GrayImage&b){if(a.width!=b.width||a.height!=b.height||a.pixels.size()!=b.pixels.size()||a.pixels.empty())return -1;double ma=0,mb=0;for(std::size_t i=0;i<a.pixels.size();++i){ma+=a.pixels[i];mb+=b.pixels[i];}ma/=a.pixels.size();mb/=b.pixels.size();double ab=0,aa=0,bb=0;for(std::size_t i=0;i<a.pixels.size();++i){double x=a.pixels[i]-ma,y=b.pixels[i]-mb;ab+=x*y;aa+=x*x;bb+=y*y;}return aa*bb>0?ab/std::sqrt(aa*bb):0;}
double gradient(const GrayImage&im){if(im.width<3||im.height<3)return 0;double total=0;std::size_t n=0;for(int y=1;y<im.height-1;y+=2)for(int x=1;x<im.width-1;x+=2){double gx=gray(im,x+1,y)-gray(im,x-1,y),gy=gray(im,x,y+1)-gray(im,x,y-1);total+=std::hypot(gx,gy);++n;}return n?total/n:0;}
double lateralFwhm(const GrayImage&im){if(im.width<3||im.height<3)return -1;int y=im.height/2,peakx=0;double peak=0;for(int x=0;x<im.width;++x)if(gray(im,x,y)>peak){peak=gray(im,x,y);peakx=x;}if(peak<=0)return -1;int l=peakx,r=peakx;while(l>0&&gray(im,l,y)>=peak*0.501187)--l;while(r+1<im.width&&gray(im,r,y)>=peak*0.501187)++r;return (r-l)*(38.4/im.width);}
class VisibleSplitterHandle final : public QSplitterHandle {
public:
    VisibleSplitterHandle(Qt::Orientation orientation,QSplitter* parent):QSplitterHandle(orientation,parent){setCursor(orientation==Qt::Vertical?Qt::SplitVCursor:Qt::SplitHCursor);setToolTip(orientation==Qt::Vertical?"Drag up or down to resize the graph and table":"Drag left or right to resize the image panels");}
protected:
    void paintEvent(QPaintEvent*) override {QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),QColor("#f0f1f4"));if(orientation()==Qt::Vertical){QRect grip(width()/2-62,height()/2-10,124,20);p.setPen(Qt::NoPen);p.setBrush(QColor("#d4d7de"));p.drawRoundedRect(grip,8,8);p.setPen(QColor("#4a4d55"));QFont f=font();f.setPointSize(8);f.setWeight(QFont::DemiBold);p.setFont(f);p.drawText(grip,Qt::AlignCenter,"DRAG TO RESIZE");}else{QRect grip(width()/2-9,height()/2-34,18,68);p.setPen(Qt::NoPen);p.setBrush(QColor("#d4d7de"));p.drawRoundedRect(grip,8,8);p.setBrush(QColor("#555a64"));for(int y=height()/2-12;y<=height()/2+12;y+=12)p.drawEllipse(QPoint(width()/2,y),2,2);}}
};
class VisibleSplitter final : public QSplitter {
public:
    explicit VisibleSplitter(Qt::Orientation orientation,QWidget* parent=nullptr):QSplitter(orientation,parent){setHandleWidth(orientation==Qt::Vertical?28:22);setChildrenCollapsible(false);}
protected:
    QSplitterHandle* createHandle() override{return new VisibleSplitterHandle(orientation(),this);}
};
}
MainWindow::MainWindow(QWidget* parent):QMainWindow(parent){setWindowTitle("Ultrasound Workbench");resize(1480,920);setMinimumSize(1120,720);setStyleSheet(R"(
QWidget{font-family:'Segoe UI';font-size:10pt;color:#1d1d1f}
QMainWindow{background:#f5f5f7}
QGroupBox{background:#ffffff;border:1px solid #e5e5ea;border-radius:16px;margin-top:14px;padding:16px;font-weight:600}
QGroupBox::title{subcontrol-origin:margin;left:16px;padding:0 6px;color:#5c5c63}
QFrame#surface{background:#ffffff;border:1px solid #e5e5ea;border-radius:18px}
QLabel#eyebrow{color:#77777e;font-size:9pt;font-weight:600;letter-spacing:0.5px}
QLabel#heroTitle{font-size:26pt;font-weight:650;color:#1d1d1f}
QLabel#bodyCopy{color:#6e6e73;font-size:11pt}
QLabel#dataValue{font-size:17pt;font-weight:650;color:#1d1d1f}
QPushButton{background:#f2f2f7;color:#202124;border:1px solid #e5e5ea;border-radius:10px;padding:10px 15px;font-weight:600}
QPushButton:hover{background:#e9e9ef}
QPushButton:disabled{background:#e8e8ed;color:#a1a1a8;border-color:#e8e8ed}
QPushButton#primary{background:#1d1d1f;color:white;border:0}
QPushButton#primary:hover{background:#36363a}
QTabWidget::pane{border:0;background:#f5f5f7}
QTabBar::tab{background:transparent;color:#6e6e73;padding:11px 18px;border:0;border-bottom:2px solid transparent}
QTabBar::tab:selected{color:#1d1d1f;border-bottom:2px solid #1d1d1f;font-weight:600}
QTableWidget{background:#ffffff;alternate-background-color:#f8f8fa;color:#1d1d1f;gridline-color:#ececf0;border:1px solid #e5e5ea;border-radius:10px;selection-background-color:#e8efff;selection-color:#1d1d1f}
QHeaderView::section{background:#f7f7f9;color:#6e6e73;border:0;border-bottom:1px solid #e5e5ea;padding:10px 8px;font-weight:600}
QComboBox,QSpinBox{background:#ffffff;color:#1d1d1f;border:1px solid #dedee3;border-radius:8px;padding:7px 9px;min-height:22px}
QProgressBar{background:#ededf0;border:0;border-radius:7px;height:18px;color:#1d1d1f;text-align:center;font-weight:600}QSplitter::handle{background:#dedee3;border-radius:3px}QSplitter::handle:hover{background:#8e8e93}
QProgressBar::chunk{background:#6e6e73;border-radius:3px}
QStatusBar{background:#f5f5f7;color:#6e6e73;border-top:1px solid #e5e5ea}
)");
 auto* root=new QWidget;auto* outer=new QVBoxLayout(root);outer->setContentsMargins(28,22,28,18);outer->setSpacing(18);auto* head=new QHBoxLayout;auto* title=new QLabel("Ultrasound Workbench");title->setStyleSheet("font-size:24pt;font-weight:650;letter-spacing:-0.4px");auto* sub=new QLabel("Plane-wave imaging · sound-speed study");sub->setStyleSheet("color:#6e6e73;font-size:11pt");auto* titles=new QVBoxLayout;titles->setSpacing(3);titles->addWidget(title);titles->addWidget(sub);head->addLayout(titles);head->addStretch();outer->addLayout(head);
 pages_=new QTabWidget;outer->addWidget(pages_,1);setCentralWidget(root);auto* p1=new QWidget;auto* p2=new QWidget;auto* p3=new QWidget;pages_->addTab(p1,"01  Import");pages_->addTab(p2,"02  Image & speeds");pages_->addTab(p3,"03  Results");
 auto*l1=new QVBoxLayout(p1);l1->setContentsMargins(26,24,26,24);l1->setSpacing(20);
 auto*heroTitle=new QLabel("Start with one acquisition");heroTitle->setObjectName("heroTitle");auto*heroCopy=new QLabel("Choose a raw EPFL .npz file. Workbench reconstructs the 1540 m/s reference, then guides you through a sound-speed comparison.");heroCopy->setObjectName("bodyCopy");heroCopy->setWordWrap(true);l1->addWidget(heroTitle);l1->addWidget(heroCopy);
 auto*importGrid=new QHBoxLayout;importGrid->setSpacing(18);auto*dropCard=new QFrame;dropCard->setObjectName("surface");auto*dropLayout=new QVBoxLayout(dropCard);dropLayout->setContentsMargins(28,26,28,26);dropLayout->setSpacing(14);auto*eyebrow=new QLabel("ACQUISITION FILE");eyebrow->setObjectName("eyebrow");dropLayout->addWidget(eyebrow);auto*fileTitle=new QLabel("Raw radio-frequency data");fileTitle->setStyleSheet("font-size:18pt;font-weight:650");dropLayout->addWidget(fileTitle);auto*fileHelp=new QLabel("Select one .npz acquisition from the in-vitro or in-vivo dataset. Probe geometry, sampling rate and steering sequence are applied automatically.");fileHelp->setObjectName("bodyCopy");fileHelp->setWordWrap(true);dropLayout->addWidget(fileHelp);importSummary_=new QLabel("No acquisition selected");importSummary_->setWordWrap(true);importSummary_->setStyleSheet("background:#f5f5f7;color:#6e6e73;border-radius:10px;padding:12px");dropLayout->addWidget(importSummary_);auto*select=new QPushButton("Choose .npz acquisition");select->setObjectName("primary");select->setMinimumHeight(44);dropLayout->addWidget(select,0,Qt::AlignLeft);dropLayout->addStretch();importGrid->addWidget(dropCard,3);
 auto*infoCard=new QFrame;infoCard->setObjectName("surface");auto*infoLayout=new QVBoxLayout(infoCard);infoLayout->setContentsMargins(24,24,24,24);infoLayout->setSpacing(14);auto*infoTitle=new QLabel("Acquisition profile");infoTitle->setStyleSheet("font-size:15pt;font-weight:650");infoLayout->addWidget(infoTitle);auto*specs=new QGridLayout;const auto addSpec=[&](int row,const QString&value,const QString&caption){auto*v=new QLabel(value);v->setObjectName("dataValue");auto*c=new QLabel(caption);c->setObjectName("bodyCopy");specs->addWidget(v,row,0);specs->addWidget(c,row,1);};addSpec(0,"105","plane-wave transmissions");addSpec(1,"192","receive elements");addSpec(2,"1540 m/s","fixed reference speed");infoLayout->addLayout(specs);auto*divider=new QFrame;divider->setFrameShape(QFrame::HLine);divider->setStyleSheet("color:#ececf0");infoLayout->addWidget(divider);auto*steps=new QLabel("01  Import one acquisition\n02  Review the reference image\n03  Compare chosen speeds");steps->setStyleSheet("color:#4b4b50;line-height:150%;font-size:11pt");infoLayout->addWidget(steps);auto*note=new QLabel("One file is processed at a time. Your original dataset stays in place.");note->setWordWrap(true);note->setObjectName("bodyCopy");infoLayout->addStretch();infoLayout->addWidget(note);importGrid->addWidget(infoCard,2);l1->addLayout(importGrid,1);connect(select,&QPushButton::clicked,this,&MainWindow::importNpz);
 auto*l2=new QHBoxLayout(p2);l2->setSpacing(0);image_=new UltrasoundDisplayWidget;image_->setMinimumSize(260,300);auto*imageBox=new QGroupBox("REFERENCE IMAGE   ·   1540 m/s");auto*ib=new QVBoxLayout(imageBox);ib->setSpacing(8);ib->addWidget(image_,1);auto*gradientMapButton=new QPushButton("Show gradient magnitude map");gradientMapButton->setCheckable(true);ib->addWidget(gradientMapButton,0,Qt::AlignLeft);connect(gradientMapButton,&QPushButton::toggled,this,[this,gradientMapButton](bool on){image_->setGradientMapEnabled(on);gradientMapButton->setText(on?"Show grayscale image":"Show gradient magnitude map");});auto*side=new QGroupBox("Explore assumed speeds");side->setMinimumWidth(340);auto*sl=new QVBoxLayout(side);auto*countRow=new QHBoxLayout;countRow->addWidget(new QLabel("Candidate count"));countRow->addStretch();count_=new QSpinBox;count_->setRange(1,12);count_->setValue(3);countRow->addWidget(count_);sl->addLayout(countRow);auto*sliderScroll=new QScrollArea;sliderScroll->setWidgetResizable(true);sliderScroll->setFrameShape(QFrame::NoFrame);sliderScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);sliderScroll->setMaximumHeight(320);auto*sliderContent=new QWidget;slidersLayout_=new QVBoxLayout(sliderContent);slidersLayout_->setContentsMargins(0,2,8,2);slidersLayout_->setSpacing(8);slidersLayout_->setSizeConstraint(QLayout::SetMinimumSize);sliderScroll->setWidget(sliderContent);sl->addWidget(sliderScroll,1);auto*roiInfo=new QLabel("Optional regions\nChoose a target and background to calculate contrast, CNR, gCNR and SNR. Other metrics are image-wide.");roiInfo->setWordWrap(true);roiInfo->setStyleSheet("color:#6e6e73;padding:8px 2px");sl->addWidget(roiInfo);auto*roiRow=new QHBoxLayout;auto*target=new QPushButton("Target region");auto*background=new QPushButton("Background region");roiRow->addWidget(target);roiRow->addWidget(background);sl->addLayout(roiRow);roiStatus_=new QLabel("Target: not selected  ·  Background: not selected");roiStatus_->setWordWrap(true);roiStatus_->setObjectName("bodyCopy");sl->addWidget(roiStatus_);measureButton_=new QPushButton("Measure speeds");measureButton_->setObjectName("primary");measureButton_->setEnabled(false);sl->addWidget(measureButton_);progress_=new QProgressBar;progress_->setRange(0,0);progress_->setTextVisible(false);progress_->hide();sl->addWidget(progress_);auto*toResults=new QPushButton("View results");sl->addWidget(toResults);sl->addStretch();auto*splitter=new VisibleSplitter(Qt::Horizontal,p2);splitter->addWidget(imageBox);splitter->addWidget(side);splitter->setStretchFactor(0,3);splitter->setStretchFactor(1,1);splitter->setCollapsible(0,false);splitter->setCollapsible(1,false);l2->addWidget(splitter);connect(count_,qOverload<int>(&QSpinBox::valueChanged),this,[this]{makeCandidateSelectors();});connect(measureButton_,&QPushButton::clicked,this,&MainWindow::measure);connect(toResults,&QPushButton::clicked,this,[this]{pages_->setCurrentIndex(2);});connect(target,&QPushButton::clicked,this,[this]{roiStep_=1;roiStatus_->setText("Draw a target rectangle on the image…");image_->setRoiSelectionEnabled(true,true);});connect(background,&QPushButton::clicked,this,[this]{roiStep_=2;roiStatus_->setText("Draw a background rectangle on the image…");image_->setRoiSelectionEnabled(true,false);});connect(image_,&UltrasoundDisplayWidget::roiSelected,this,&MainWindow::updateRois);makeCandidateSelectors();
 auto*l3=new QVBoxLayout(p3);l3->setContentsMargins(20,18,20,20);l3->setSpacing(14);auto*top=new QHBoxLayout;metricChoice_=new QComboBox;metricChoice_->addItems({"Cyst contrast","CNR","Generalized CNR","Speckle SNR","Normalized cross-correlation","Gradient magnitude","Lateral FWHM","Phase coherence"});top->addWidget(new QLabel("Metric"));top->addWidget(metricChoice_);top->addStretch();auto*csv=new QPushButton("Export CSV");csv->setObjectName("primary");top->addWidget(csv);l3->addLayout(top);resultsSummary_=new QLabel("Run a comparison to populate the results. The 1540 m/s reference is included automatically.");resultsSummary_->setObjectName("bodyCopy");resultsSummary_->setStyleSheet("background:white;border:1px solid #e5e5ea;border-radius:12px;padding:13px 16px");l3->addWidget(resultsSummary_);table_=new QTableWidget(0,10);table_->setHorizontalHeaderLabels({"Speed\n(m/s)","Contrast\n(dB)","CNR","gCNR","SNR\n(dB)","NCC vs\n1540","Gradient","Lateral FWHM\n(mm)","Phase\ncoherence","Runtime\n(ms)"});table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);table_->horizontalHeader()->setStretchLastSection(false);table_->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);table_->horizontalHeader()->setMinimumSectionSize(82);table_->verticalHeader()->setVisible(false);table_->verticalHeader()->setDefaultSectionSize(38);table_->setAlternatingRowColors(true);table_->setEditTriggers(QAbstractItemView::NoEditTriggers);table_->setSelectionBehavior(QAbstractItemView::SelectRows);table_->setShowGrid(false);table_->setMinimumHeight(230);auto*resultsSplitter=new VisibleSplitter(Qt::Vertical,p3);table_->setMinimumHeight(190);resultsSplitter->addWidget(table_);plot_=new PlotWidget;plot_->setMinimumHeight(150);resultsSplitter->addWidget(plot_);resultsSplitter->setStretchFactor(0,1);resultsSplitter->setStretchFactor(1,2);resultsSplitter->setChildrenCollapsible(false);l3->addWidget(resultsSplitter,1);connect(csv,&QPushButton::clicked,this,&MainWindow::exportCsv);connect(metricChoice_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{if(rows_.empty())return;std::vector<double>x,y;for(const auto&r:rows_){double value=-1;switch(metricChoice_->currentIndex()){case 0:value=r.cystContrast;break;case 1:value=r.cnr;break;case 2:value=r.gcnr;break;case 3:value=r.snr;break;case 4:value=r.ncc;break;case 5:value=r.gradient;break;case 6:value=r.fwhm;break;default:value=r.phase;break;}if(std::isfinite(value)&&(value>=0||metricChoice_->currentIndex()==0)){x.push_back(r.speed);y.push_back(value);}}plot_->setSeries(x,y,-1,metricChoice_->currentText()+" by assumed speed");});
 auto*p4=new QWidget;pages_->addTab(p4,"04  Image comparison");auto*l4=new QVBoxLayout(p4);l4->setContentsMargins(20,18,20,20);l4->setSpacing(12);auto*galleryTitle=new QLabel("Compare beamformed images");galleryTitle->setStyleSheet("font-size:20pt;font-weight:650");l4->addWidget(galleryTitle);gallerySummary_=new QLabel("Run Measure on the speed page to populate this gallery. Each image is labelled with its assumed speed.");gallerySummary_->setObjectName("bodyCopy");gallerySummary_->setWordWrap(true);l4->addWidget(gallerySummary_);auto*galleryScroll=new QScrollArea;galleryScroll->setWidgetResizable(true);galleryScroll->setFrameShape(QFrame::NoFrame);galleryContent_=new QWidget;auto*galleryLayout=new QVBoxLayout(galleryContent_);galleryLayout->setContentsMargins(2,2,10,2);galleryRows_=new VisibleSplitter(Qt::Vertical,galleryContent_);galleryRows_->setChildrenCollapsible(false);galleryLayout->addWidget(galleryRows_);galleryScroll->setWidget(galleryContent_);l4->addWidget(galleryScroll,1);
 status_=new QLabel("Ready · import one EPFL .npz acquisition");statusBar()->addWidget(status_,1);connect(&imageWatcher_,&QFutureWatcher<GrayImage>::finished,this,[this]{image_->setImage(imageWatcher_.result());progress_->hide();measureButton_->setEnabled(true);status_->setText("1540 m/s reference ready · choose candidate speeds and press Measure");});connect(&measureWatcher_,&QFutureWatcher<ComparisonResult>::finished,this,[this]{auto result=measureWatcher_.result();rows_=result.rows;table_->setRowCount(static_cast<int>(rows_.size()));for(int i=0;i<table_->rowCount();++i){const auto&r=rows_[i];QVector<double>v={double(r.speed),r.cystContrast,r.cnr,r.gcnr,r.snr,r.ncc,r.gradient,r.fwhm,r.phase,r.runtimeMs};for(int c=0;c<v.size();++c){const bool missing=!std::isfinite(v[c])||(c!=1&&v[c]<0);auto*cell=new QTableWidgetItem(missing?QStringLiteral("N/A"):QString::number(v[c],'g',5));if(c==1)cell->setToolTip("Signed target/background contrast in dB; a negative value is valid and means the target ROI is brighter than the background ROI.");cell->setTextAlignment(Qt::AlignCenter);if(r.speed==1540)cell->setBackground(QColor("#eef2ff"));table_->setItem(i,c,cell);}}while(galleryRows_->count()){auto*w=galleryRows_->widget(0);w->setParent(nullptr);delete w;}for(std::size_t i=0;i<result.images.size();i+=2){auto*row=new VisibleSplitter(Qt::Horizontal,galleryRows_);row->setChildrenCollapsible(false);row->setMinimumHeight(300);for(std::size_t j=i;j<std::min(i+2,result.images.size());++j){const auto&entry=result.images[j];auto*card=new QGroupBox(entry.speed==1540?QStringLiteral("1540 m/s · Reference"):QString("%1 m/s · Candidate").arg(entry.speed));auto*cardLayout=new QVBoxLayout(card);auto*display=new UltrasoundDisplayWidget;display->setMinimumSize(230,220);display->setImage(entry.image);cardLayout->addWidget(display,1);row->addWidget(card);}galleryRows_->addWidget(row);}gallerySummary_->setText(QString("%1 beamformed images · reference and candidates are displayed in speed order. Images use the same display scaling for direct visual comparison.").arg(result.images.size()));resultsSummary_->setText(QString("%1 speed settings measured, including the fixed 1540 m/s reference. %2").arg(rows_.size()).arg(targetRoi_.isNull()||backgroundRoi_.isNull()?"Select separate target and background regions to calculate contrast, CNR, gCNR and SNR.":"Target and background regions were applied consistently to every speed."));progress_->setRange(0,100);progress_->setValue(100);progress_->setTextVisible(true);progress_->setFormat("Completed");progress_->show();measureButton_->setEnabled(true);status_->setText("Measurement completed · reference speed fixed at 1540 m/s");metricChoice_->currentIndexChanged(0);});}
void MainWindow::makeCandidateSelectors(){
 std::vector<int> previous;previous.reserve(candidateSelectors_.size());for(auto*selector:candidateSelectors_)previous.push_back(selector->value());
 while(auto*i=slidersLayout_->takeAt(0)){if(auto*w=i->widget())delete w;delete i;}
 candidateSelectors_.clear();
 for(int n=0;n<count_->value();++n){
  auto*row=new QWidget;row->setMinimumHeight(44);
  auto*line=new QHBoxLayout(row);line->setContentsMargins(0,2,0,2);line->setSpacing(12);
  auto*name=new QLabel(QString("Candidate %1").arg(n+1));name->setStyleSheet("color:#6e6e73;font-weight:500");
  auto*speed=new QSpinBox;speed->setRange(1300,1800);speed->setSingleStep(1);speed->setAccelerated(true);speed->setKeyboardTracking(false);speed->setValue(n<static_cast<int>(previous.size())?previous[static_cast<std::size_t>(n)]:(n==0?1500:n==1?1520:n==2?1560:1540+n*10));speed->setSuffix(" m/s");speed->setMinimumWidth(124);speed->setAlignment(Qt::AlignRight);
  line->addWidget(name);line->addStretch();line->addWidget(speed);slidersLayout_->addWidget(row);candidateSelectors_.push_back(speed);
 }
 measureButton_->setEnabled(iq_.valid());
}void MainWindow::importNpz(){const QString in=QFileDialog::getOpenFileName(this,"Choose one EPFL raw-RF acquisition",{},"EPFL raw RF (*.npz)");if(in.isEmpty())return;const QString appDir=QCoreApplication::applicationDirPath();QString script;const QStringList scripts={appDir+"/tools/convert_epfl_npz.py",appDir+"/../tools/convert_epfl_npz.py",QDir::currentPath()+"/tools/convert_epfl_npz.py"};for(const auto&s:scripts)if(QFileInfo::exists(s)){script=QFileInfo(s).absoluteFilePath();break;}if(script.isEmpty()){QMessageBox::critical(this,"Importer missing","The package is incomplete: tools/convert_epfl_npz.py is missing.");return;}QString angles;const QStringList candidates={appDir+"/in_vitro/settings/steering_angles.npy",appDir+"/../in_vitro/settings/steering_angles.npy",QDir::currentPath()+"/in_vitro/settings/steering_angles.npy"};for(const auto&s:candidates)if(QFileInfo::exists(s)){angles=QFileInfo(s).absoluteFilePath();break;}if(angles.isEmpty()){QMessageBox::critical(this,"Settings missing","The package is incomplete: in_vitro/settings/steering_angles.npy is missing.");return;}const QString bundledPython=appDir+"/python/python.exe";QString python=bundledPython;if(!QFileInfo::exists(python)){python=QStandardPaths::findExecutable("python");if(python.isEmpty())python=QStandardPaths::findExecutable("python3");}if(python.isEmpty()){QMessageBox::critical(this,"Python required","This package is missing its bundled Python runtime.");return;}sourcePath_=in;importSummary_->setText(QString("%1\nImporting acquisition…").arg(QFileInfo(in).fileName()));tempRfPath_=QDir::tempPath()+"/USWorkbench_"+QFileInfo(in).completeBaseName()+".bin";status_->setText("Importing acquisition and beamforming at 1540 m/s…");importer_=new QProcess(this);QProcessEnvironment env=QProcessEnvironment::systemEnvironment();if(QFileInfo(python).absoluteFilePath()==QFileInfo(bundledPython).absoluteFilePath()){const QString root=appDir+"/python";env.insert("PYTHONHOME",root);env.insert("PYTHONPATH",root+"/Lib/site-packages");env.insert("PYTHONNOUSERSITE","1");}importer_->setProcessEnvironment(env);connect(importer_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){QString err=QString::fromLocal8Bit(importer_->readAllStandardError());importer_->deleteLater();importer_=nullptr;if(code!=0){QMessageBox::critical(this,"Import failed",err);status_->setText("Import failed");importSummary_->setText("Import failed · check the acquisition and bundled importer");return;}loadBinary(tempRfPath_);});importer_->start(python,{script,in,tempRfPath_,"--angles",angles,"--sample-rate","27777777.77777778","--center-frequency","7300000","--pitch-mm","0.2","--sound-speed","1540"});}
void MainWindow::loadBinary(const QString&p){auto result=DatasetLoader().load(p.toStdString());if(!result){QMessageBox::critical(this,"Could not load RF",QString::fromStdString(result.error));status_->setText("Could not read converted RF data");return;}rf_=result.data;iq_=beamformer_.demodulate(rf_);importSummary_->setText(QString("%1\n%2 transmissions  ·  %3 receive elements  ·  %4 samples\nProbe: GE 11L-D  ·  reference: 1540 m/s").arg(QFileInfo(sourcePath_).fileName()).arg(rf_.transmissionCount).arg(rf_.geometry.channels).arg(rf_.samplesPerChannel));targetRoi_={};backgroundRoi_={};image_->setRois({},{});roiStatus_->setText("Target: not selected  ·  Background: not selected");pages_->setCurrentIndex(1);measureButton_->setEnabled(false);progress_->show();status_->setText(QString("Building 1540 m/s reference · %1 plane waves × %2 receive elements…").arg(rf_.transmissionCount).arg(rf_.geometry.channels));const IqData data=iq_;imageWatcher_.setFuture(QtConcurrent::run([data]{BeamformerEngine bf;ScanConverter sc;return sc.convert(bf.beamform(data,96,1540),512,512,60);}));}
void MainWindow::updateRois(const QRect&r){const int selected=roiStep_;roiStep_=0;image_->setRoiSelectionEnabled(false,true);if(r.width()<3||r.height()<3){status_->setText("Region too small · draw a larger rectangle");return;}const QRect other=selected==1?backgroundRoi_:targetRoi_;if(!other.isNull()&&!r.intersected(other).isEmpty()){status_->setText("Regions overlap · draw target and background separately");return;}if(selected==1)targetRoi_=r;else if(selected==2)backgroundRoi_=r;image_->setRois(targetRoi_,backgroundRoi_);roiStatus_->setText(QString("Target: %1  ·  Background: %2").arg(targetRoi_.isNull()?"not selected":"selected").arg(backgroundRoi_.isNull()?"not selected":"selected"));status_->setText("ROI saved · used consistently for each candidate speed");}
void MainWindow::measure(){if(!iq_.valid()){status_->setText("Import one acquisition before measurement");return;}if(targetRoi_.isNull()||backgroundRoi_.isNull()){QMessageBox::information(this,"Select both regions","Draw a target region and a separate background region first. This enables contrast, CNR, gCNR and SNR for every speed.");status_->setText("Select target and background regions before measuring");return;}if(!targetRoi_.intersected(backgroundRoi_).isEmpty()){QMessageBox::warning(this,"Regions overlap","Target and background regions must be separate. Please redraw one of them.");return;}std::vector<int> speeds;for(auto*speed:candidateSelectors_)speeds.push_back(speed->value());if(std::set<int>(speeds.begin(),speeds.end()).size()!=speeds.size()||std::find(speeds.begin(),speeds.end(),1540)!=speeds.end()){QMessageBox::warning(this,"Speed values must be unique","Each candidate needs a unique speed; 1540 m/s is reserved for the reference.");return;}measureButton_->setEnabled(false);progress_->setRange(0,0);progress_->setTextVisible(true);progress_->setFormat("Measuring…");progress_->show();status_->setText(QString("Measuring 1540 m/s reference and %1 candidate speeds…").arg(speeds.size()));const auto data=iq_;const auto candidates=speeds;const QRect tr=targetRoi_,br=backgroundRoi_;measureWatcher_.setFuture(QtConcurrent::run([data,candidates,tr,br]{ComparisonResult result;std::vector<int>all={1540};all.insert(all.end(),candidates.begin(),candidates.end());std::sort(all.begin(),all.end());all.erase(std::unique(all.begin(),all.end()),all.end());GrayImage ref;for(int speed:all){QElapsedTimer timer;timer.start();BeamformerEngine bf;ScanConverter sc;double phase=-1;auto beams=bf.beamform(data,96,speed,1.5,&phase);auto im=sc.convert(beams,512,512,60);if(speed==1540)ref=im;result.images.push_back({speed,im});auto t=roiValues(im,tr),b=roiValues(im,br);ComparisonRow r;r.speed=speed;r.phase=phase;r.gradient=gradient(im);r.fwhm=lateralFwhm(im);r.runtimeMs=timer.elapsed();if(!t.empty()&&!b.empty()){double mt=mean(t),mb=mean(b),st=sd(t),sb=sd(b);if(mt>0&&mb>0)r.cystContrast=20*std::log10(mb/mt);const double pooled=std::sqrt(st*st+sb*sb);if(pooled>1e-12)r.cnr=std::abs(mt-mb)/pooled;r.gcnr=generalizedCnr(t,b);if(sb>1e-12&&mb>0)r.snr=20*std::log10(mb/sb);}result.rows.push_back(r);}for(auto&r:result.rows){auto it=std::find_if(result.images.begin(),result.images.end(),[&](const SpeedImage&i){return i.speed==r.speed;});if(it!=result.images.end())r.ncc=correlation(ref,it->image);}return result;}));}
void MainWindow::exportCsv(){if(rows_.empty()){QMessageBox::information(this,"No results","Measure at least one candidate speed first.");return;}auto path=QFileDialog::getSaveFileName(this,"Export measurements",QFileInfo(sourcePath_).completeBaseName()+"_metrics.csv","CSV (*.csv)");if(path.isEmpty())return;QSaveFile f(path);if(!f.open(QIODevice::WriteOnly|QIODevice::Text)){QMessageBox::warning(this,"Export failed",f.errorString());return;}QTextStream o(&f);o<<"speed_mps,cyst_contrast_db,cnr,gcnr,snr_db,ncc_vs_1540,gradient_magnitude,lateral_fwhm_mm,phase_coherence,runtime_ms\n";for(const auto&r:rows_)o<<r.speed<<','<<r.cystContrast<<','<<r.cnr<<','<<r.gcnr<<','<<r.snr<<','<<r.ncc<<','<<r.gradient<<','<<r.fwhm<<','<<r.phase<<','<<r.runtimeMs<<'\n';if(f.commit())status_->setText("CSV exported");}
}
````

## src/ui/PlotWidget.h

Declares the plot widget used for metric-versus-speed graphs.

````cpp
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
````

## src/ui/PlotWidget.cpp

Implements resizable metric plotting and graph drawing from the measured speed/result pairs.

````cpp
#include "PlotWidget.h"
#include <QPainter>
#include <algorithm>
namespace uswb {
PlotWidget::PlotWidget(QWidget*p):QWidget(p){setMinimumHeight(145);setStyleSheet("background:#fff;border:1px solid #e5e7eb;border-radius:10px;");}
void PlotWidget::setSeries(const std::vector<double>&x,const std::vector<double>&y,int s,const QString&t){x_=x;y_=y;selected_=s;title_=t;update();}
void PlotWidget::paintEvent(QPaintEvent*){
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),Qt::white);
    QRectF area=rect().adjusted(48,34,-14,-36);p.setPen(QColor("#252932"));QFont f=font();f.setWeight(QFont::DemiBold);p.setFont(f);p.drawText(QRectF(12,8,width()-24,20),Qt::AlignLeft|Qt::AlignVCenter,title_);
    const bool profile=title_.contains("profile",Qt::CaseInsensitive);double ymin=0,ymax=1;if(!profile&&!y_.empty()){const auto mm=std::minmax_element(y_.begin(),y_.end());ymin=*mm.first;ymax=*mm.second;if(std::abs(ymax-ymin)<1e-9){const double pad=std::max(0.05,std::abs(ymax)*0.1);ymin-=pad;ymax+=pad;}else{const double pad=(ymax-ymin)*0.12;ymin-=pad;ymax+=pad;}}else if(profile){ymin=-60;ymax=0;}
    for(int i=0;i<=4;++i){const double y=area.top()+area.height()*i/4.0;p.setPen(QPen(QColor("#edf0f3"),1));p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));p.setPen(QColor("#737983"));const double value=ymax-(ymax-ymin)*i/4.0;const QString label=QString::number(value,'g',3);p.drawText(QRectF(3,y-8,40,16),Qt::AlignRight|Qt::AlignVCenter,label);}
    p.setPen(QColor("#c9cdd3"));p.drawLine(area.bottomLeft(),area.bottomRight());
    const QString xCaption=profile?"Lateral distance (mm)":"Sound speed (m/s)";p.setPen(QColor("#737983"));p.setFont(font());p.drawText(QRectF(area.left(),area.bottom()+8,area.width(),18),Qt::AlignCenter,xCaption);
    if(x_.empty()||x_.size()!=y_.size()) {p.setPen(QColor("#a0a5ad"));p.drawText(area,Qt::AlignCenter,"Run auto-calibration or load data to see results");return;}
    const double xmin=*std::min_element(x_.begin(),x_.end()),xmax=*std::max_element(x_.begin(),x_.end());auto point=[&](std::size_t i){return QPointF(area.left()+(x_[i]-xmin)/std::max(1e-9,xmax-xmin)*area.width(),area.bottom()-(std::clamp(y_[i],ymin,ymax)-ymin)/(ymax-ymin)*area.height());};
    p.setPen(QPen(QColor("#4f6bed"),2.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));for(std::size_t i=1;i<x_.size();++i)p.drawLine(point(i-1),point(i));for(std::size_t i=0;i<x_.size();++i){p.setPen(Qt::white);p.setBrush(QColor("#4f6bed"));p.drawEllipse(point(i),3.5,3.5);}
    if(selected_>=0&&static_cast<std::size_t>(selected_)<x_.size()){const auto q=point(static_cast<std::size_t>(selected_));p.setPen(QPen(QColor("#e5484d"),1.5,Qt::DashLine));p.drawLine(q.x(),area.top(),q.x(),area.bottom());p.setPen(QColor("#e5484d"));p.drawText(QRectF(q.x()-35,area.top()+2,70,17),Qt::AlignCenter,QString::number(x_[selected_],profile?'f':'f',profile?1:0));}
    p.setPen(QColor("#737983"));p.drawText(QRectF(area.left()-10,area.bottom()+1,60,14),Qt::AlignLeft,QString::number(xmin,'f',profile?1:0));p.drawText(QRectF(area.right()-60,area.bottom()+1,60,14),Qt::AlignRight,QString::number(xmax,'f',profile?1:0));
}
}
````

## src/ui/UltrasoundDisplayWidget.h

Declares the ultrasound image display widget, including ROI interaction and image sizing behavior.

````cpp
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
````

## src/ui/UltrasoundDisplayWidget.cpp

Implements ultrasound image rendering and mouse-based target/background ROI selection.

````cpp
#include "UltrasoundDisplayWidget.h"
#include <QPainter>
#include <QMouseEvent>
#include <algorithm>
#include <cmath>
namespace uswb {
UltrasoundDisplayWidget::UltrasoundDisplayWidget(QWidget* p):QWidget(p){setMinimumSize(250,250);setAutoFillBackground(true);opacity_=new QGraphicsOpacityEffect(this);setGraphicsEffect(opacity_);fade_=new QPropertyAnimation(opacity_,"opacity",this);fade_->setDuration(150);}
void UltrasoundDisplayWidget::setImage(const GrayImage& im){if(im.width<=0||im.height<=0||im.pixels.size()!=static_cast<std::size_t>(im.width)*im.height){image_={};gradientMap_={};update();return;}QImage q(im.width,im.height,QImage::Format_Grayscale8);for(int y=0;y<im.height;++y)std::copy_n(im.pixels.data()+static_cast<std::size_t>(y)*im.width,im.width,q.scanLine(y));image_=q;gradientMap_=QImage(im.width,im.height,QImage::Format_RGB32);std::vector<double> magnitude(static_cast<std::size_t>(im.width)*im.height);std::vector<double> values;values.reserve(magnitude.size());double maximum=0;for(int y=0;y<im.height;++y)for(int x=0;x<im.width;++x){const int gx=static_cast<int>(image_.pixelColor(std::min(x+1,im.width-1),y).value())-static_cast<int>(image_.pixelColor(std::max(x-1,0),y).value());const int gy=static_cast<int>(image_.pixelColor(x,std::min(y+1,im.height-1)).value())-static_cast<int>(image_.pixelColor(x,std::max(y-1,0)).value());const double m=std::hypot(gx,gy);magnitude[static_cast<std::size_t>(y)*im.width+x]=m;values.push_back(m);}if(!values.empty()){const auto percentile=static_cast<std::size_t>(0.98*(values.size()-1));std::nth_element(values.begin(),values.begin()+percentile,values.end());maximum=std::max(1.0,values[percentile]);}for(int y=0;y<im.height;++y)for(int x=0;x<im.width;++x){const double t=std::clamp(magnitude[static_cast<std::size_t>(y)*im.width+x]/maximum,0.0,1.0);const int r=static_cast<int>(255*std::clamp(1.7*t-0.25,0.0,1.0)),g=static_cast<int>(255*std::clamp(1.6*t-0.05,0.0,1.0)),b=static_cast<int>(255*std::clamp(1.0-1.4*t,0.0,1.0));gradientMap_.setPixelColor(x,y,QColor(r,g,b));}update();fade_->stop();fade_->setStartValue(0.82);fade_->setEndValue(1.0);fade_->start();}
void UltrasoundDisplayWidget::setGradientMapEnabled(bool enabled){gradientMapEnabled_=enabled;update();}
void UltrasoundDisplayWidget::setRois(const QRect& cyst,const QRect& background){cystRoi_=cyst;backgroundRoi_=background;update();}
void UltrasoundDisplayWidget::setRoiSelectionEnabled(bool enabled,bool cyst){roiSelectionEnabled_=enabled;selectingCyst_=cyst;dragging_=false;dragRect_={};setCursor(enabled?Qt::CrossCursor:Qt::ArrowCursor);update();}
void UltrasoundDisplayWidget::paintEvent(QPaintEvent*){QPainter p(this);p.fillRect(rect(),QColor("#111318"));if(!image_.isNull())p.drawImage(rect(),gradientMapEnabled_?gradientMap_:image_);else{p.setPen(QColor("#a6abb3"));p.drawText(rect(),Qt::AlignCenter,"Open RF data to view image");return;}auto displayRect=[this](const QRect& r){return QRectF(r.x()*width()/static_cast<double>(image_.width()),r.y()*height()/static_cast<double>(image_.height()),r.width()*width()/static_cast<double>(image_.width()),r.height()*height()/static_cast<double>(image_.height()));};p.setBrush(Qt::NoBrush);if(!cystRoi_.isNull()){p.setPen(QPen(QColor("#32c77b"),2));p.drawRect(displayRect(cystRoi_));}if(!backgroundRoi_.isNull()){p.setPen(QPen(QColor("#ffb547"),2));p.drawRect(displayRect(backgroundRoi_));}if(dragging_){p.setPen(QPen(selectingCyst_?QColor("#32c77b"):QColor("#ffb547"),2,Qt::DashLine));p.fillRect(dragRect_,QColor(255,255,255,30));p.drawRect(dragRect_);}}
void UltrasoundDisplayWidget::mousePressEvent(QMouseEvent* e){if(!roiSelectionEnabled_||e->button()!=Qt::LeftButton)return;dragStart_=e->pos();dragRect_=QRect(dragStart_,dragStart_);dragging_=true;update();}
void UltrasoundDisplayWidget::mouseMoveEvent(QMouseEvent* e){if(!dragging_)return;dragRect_=QRect(dragStart_,e->pos()).normalized();update();}
void UltrasoundDisplayWidget::mouseReleaseEvent(QMouseEvent* e){if(!dragging_||e->button()!=Qt::LeftButton)return;dragging_=false;const QRect display=QRect(dragStart_,e->pos()).normalized().intersected(rect());QRect imageRect(static_cast<int>(std::floor(display.left()*image_.width()/static_cast<double>(width()))),static_cast<int>(std::floor(display.top()*image_.height()/static_cast<double>(height()))),static_cast<int>(std::ceil(display.width()*image_.width()/static_cast<double>(width()))),static_cast<int>(std::ceil(display.height()*image_.height()/static_cast<double>(height()))));emit roiSelected(imageRect.normalized());update();}
}
````

## tools/convert_epfl_npz.py

Converts a single EPFL-style NPZ acquisition into the binary format consumed by the C++ loader, applying the configured metadata and validating the input shape.

````python
#!/usr/bin/env python3
"""Convert the EPFL GE 11L-D ultrafast RF dataset to USRF2.

The EPFL acquisition is distributed as NumPy .npz files. The USRF2 container
preserves each plane-wave transmission and angle for the workbench CPWC path.
Install numpy with `python -m pip install numpy`.

Example (supply the exact acquisition settings from the dataset settings files):
  python convert_epfl_npz.py acquisition.npz output.bin --angles steering_angles.npy \
      --sample-rate 30000000 --center-frequency 7300000 --pitch-mm 0.2
"""
import argparse
import math
import struct
import sys

MAGIC = b"USRF2\0\0\0"


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", help="one EPFL acquisition .npz")
    p.add_argument("output", help="USRF2 output .bin")
    p.add_argument("--angles", required=True, help="NumPy file containing the transmission angles in radians")
    p.add_argument("--sample-rate", required=True, type=float, help="sampling frequency in Hz from the dataset settings")
    p.add_argument("--center-frequency", required=True, type=float, help="probe center frequency in Hz")
    p.add_argument("--pitch-mm", required=True, type=float, help="linear-array element pitch in mm")
    p.add_argument("--sound-speed", type=float, default=1540.0, help="nominal reconstruction speed in m/s")
    p.add_argument("--key", default="data", help="RF array key inside the NPZ (default: data)")
    args = p.parse_args()
    try:
        import numpy as np
    except ImportError:
        sys.exit("Missing NumPy. Install it with: python -m pip install numpy")
    if not all(math.isfinite(v) and v > 0 for v in (args.sample_rate,args.center_frequency,args.pitch_mm,args.sound_speed)):
        sys.exit("Acquisition settings must be finite positive values.")
    with np.load(args.input,allow_pickle=False) as source:
        if args.key not in source:
            sys.exit(f"Array {args.key!r} is missing. Available arrays: {', '.join(source.files)}")
        data=np.asarray(source[args.key])
    if data.ndim!=3:
        sys.exit(f"Expected 3D [transmission, channel, sample] RF array, received shape {data.shape}.")
    # Normalize to [transmission, sample, channel].
    if data.shape[1] < data.shape[2]:
        data=data.transpose(0,2,1)
    tx,samples,channels=data.shape
    if not (1<=tx<=10000 and 1<=channels<=1024 and samples>0):
        sys.exit(f"Unsupported acquisition dimensions {data.shape}.")
    angles=np.asarray(np.load(args.angles),dtype=np.float32).reshape(-1)
    if angles.size!=tx or not np.isfinite(angles).all():
        sys.exit(f"Angle count ({angles.size}) must match transmission count ({tx}).")
    if np.max(np.abs(angles))>math.pi:
        sys.exit("Angles must be supplied in radians; detected degree-like values.")
    if not np.isfinite(data).all():
        sys.exit("RF array contains NaN or infinity values.")
    if np.issubdtype(data.dtype,np.floating) and data.size and np.max(np.abs(data))<=1:
        data=data*32767
    data=np.clip(np.rint(data),-32768,32767).astype("<i2",copy=False)
    with open(args.output,"wb") as out:
        out.write(MAGIC)
        out.write(struct.pack("<IIIffff",channels,samples,tx,args.sample_rate,args.center_frequency,args.pitch_mm*1e-3,args.sound_speed))
        out.write(angles.astype("<f4").tobytes())
        out.write(data.tobytes(order="C"))
    print(f"Converted {tx} transmissions × {samples} samples × {channels} channels to {args.output}")


if __name__=="__main__":
    main()
````

## CMakeLists.txt

CMake build definition: identifies C++ sources, Qt modules, and optional HDF5 support.

````cmake
cmake_minimum_required(VERSION 3.21)
project(UltrasoundWorkbench LANGUAGES CXX)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets Concurrent)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Concurrent)
qt_add_executable(US_Workbench
  src/main.cpp
  src/dsp/BeamformerEngine.cpp
  src/dsp/EnvelopeDetector.cpp
  src/dsp/ScanConverter.cpp
  src/io/DatasetLoader.cpp
  src/ui/MainWindow.cpp
  src/ui/UltrasoundDisplayWidget.cpp
  src/ui/PlotWidget.cpp
  src/dsp/Types.h src/dsp/BeamformerEngine.h src/dsp/EnvelopeDetector.h src/dsp/ScanConverter.h
  src/io/DatasetLoader.h src/ui/MainWindow.h src/ui/UltrasoundDisplayWidget.h src/ui/PlotWidget.h)
set_target_properties(US_Workbench PROPERTIES WIN32_EXECUTABLE ON)
target_include_directories(US_Workbench PRIVATE src)
target_link_libraries(US_Workbench PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Concurrent)
````

## UltrasoundWorkbench.pro

Qt qmake project file listing the application sources, headers, and Qt dependencies.

````qmake
QT += widgets concurrent
CONFIG += c++17
TEMPLATE = app
TARGET = US_Workbench
INCLUDEPATH += src
SOURCES += src/main.cpp \
    src/dsp/BeamformerEngine.cpp src/dsp/EnvelopeDetector.cpp src/dsp/ScanConverter.cpp \
    src/io/DatasetLoader.cpp src/ui/MainWindow.cpp \
    src/ui/UltrasoundDisplayWidget.cpp src/ui/PlotWidget.cpp
HEADERS += src/dsp/Types.h src/dsp/BeamformerEngine.h src/dsp/EnvelopeDetector.h \
    src/dsp/ScanConverter.h src/io/DatasetLoader.h src/ui/MainWindow.h \
    src/ui/UltrasoundDisplayWidget.h src/ui/PlotWidget.h
````

## in_vitro/settings/beamforming_settings.yaml

Dataset-side acquisition settings relevant to interpreting the converter defaults and the array/transmit setup. The application currently passes some defaults directly when invoking the NPZ converter; compare these values before treating the metadata as a validated calibration.

````yaml
transducer:
  model: "GE 11L-D"
  type: "linear_array"
  c0: 1540.0                               # speed of sound [m/s]
  center_frequency: 7300000                # center frequency [Hz]
  transmit_frequency: 5208333.333333333    # TX frequency used [Hz]
  bandwidth_fraction: 0.75                 # 75% bandwidth at -6 dB
  n_elements: 192
  pitch: 0.0002                           # element pitch [m]
  element_width: 3.797260273972603e-05   # element width [m]
  elevation_aperture: 0.004                     # [m]
  elevation_focus: 0.017                    # [m]
  wavelength: 0.00021095890410958906       # [m]

pulse:
  excitation_cycles: 1
  peak_time: 2.939999999e-07      # [s]
  lens_correction: 1.36986301369863e-07   # [s]
  peak_to_peak_voltage: 40                 # [V]

acquisition:
  sampling_frequency: 27777777.77777778    # sampling frequency [Hz]
  n_compounded_acquisitions: 105             # number of plane waves  
  pulse_repetition_frequency: 9000.0        # [Hz]

beamforming:
  # --- Steering angles ---
  steering_angles_file: "steering_angles.npy"
  steering_angles_units: "radians"
  steering_angles_count: 105
  steering_angles_min_rad: -0.28134708
  steering_angles_max_rad: 0.28134708
  steering_angles_spacing_degrees: 0.32
  steering_angles_distribution: "alternating steering angle sequence"
  steering_angles_zero_included: true

  # --- Time axes ---
  time_axis_file: "time_axis.npy"
  time_axis_units: "seconds"

  time_axis_per_angle_file: "time_axis_per_angle.npy"
  time_axis_per_angle_units: "seconds"

  # --- TX (transmit) settings ---
  transmit:
    apodization: "uniform"
    apodization_values: "all ones"
    aperture_size_elements: 192

  # --- RX (receive) settings ---
  receive:
    apodization: "uniform"
    apodization_values: "all ones"
    aperture_size_elements: 192
````
