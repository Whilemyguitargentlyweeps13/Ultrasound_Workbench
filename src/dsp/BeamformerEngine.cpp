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
