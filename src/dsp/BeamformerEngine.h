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
