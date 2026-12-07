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
