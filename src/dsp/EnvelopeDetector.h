#pragma once
#include "Types.h"
namespace uswb {
class EnvelopeDetector { public: std::vector<std::uint8_t> detect(const std::vector<IqSample>& line, double dynamicRangeDb=60.0) const; };
}
