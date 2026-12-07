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
