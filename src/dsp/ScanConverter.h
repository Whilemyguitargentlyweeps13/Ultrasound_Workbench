#pragma once
#include "Types.h"
namespace uswb { class ScanConverter { public: GrayImage convert(const BeamLines& beams,int width=512,int height=512,double dynamicRangeDb=60) const; }; }
