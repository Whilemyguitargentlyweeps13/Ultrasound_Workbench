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
