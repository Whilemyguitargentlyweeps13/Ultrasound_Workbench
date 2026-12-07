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
