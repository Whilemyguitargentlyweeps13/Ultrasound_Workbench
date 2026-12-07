#pragma once
#include "../dsp/Types.h"
#include <string>
namespace uswb {
struct LoadResult { RfData data; IqData iq; bool isIq=false; std::string error; explicit operator bool() const { return isIq ? iq.valid() : data.valid(); } };
class DatasetLoader { public: LoadResult load(const std::string& path) const; };
}
