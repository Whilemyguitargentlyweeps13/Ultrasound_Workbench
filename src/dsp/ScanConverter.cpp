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
