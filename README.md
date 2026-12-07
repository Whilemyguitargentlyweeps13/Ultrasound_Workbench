# Ultrasound Workbench

Ultrasound Workbench is a Qt desktop research application for studying how the assumed speed of sound changes plane-wave ultrasound reconstructions. It is designed to make controlled, repeatable comparisons: the same raw acquisition and probe settings are reconstructed at a fixed 1540 m/s reference speed and at user-selected candidate speeds.

The reported speed is an **effective beamforming setting for the selected acquisition and metric**. It is not a measurement of the true sound-speed distribution in tissue and is not intended for diagnosis.

## What the application does

1. **Load one acquisition.** Select an EPFL raw RF `.npz` acquisition. The importer uses `tools/convert_epfl_npz.py` to read the dataset format and its acquisition metadata.
2. **Create a reference.** Reconstruct the acquisition at 1540 m/s using the GE 11L-D probe and plane-wave acquisition geometry.
3. **Explore assumed speeds.** Set several distinct candidate speeds and reconstruct comparable images from the same acquisition.
4. **Inspect image quality.** View candidate images alongside the reference, choose a metric, and compare per-speed results in a table and plot.
5. **Measure optional regions.** Draw target and background regions on the reference image when you can identify appropriate phantom regions. Region-based measures are computed consistently across the selected speeds.
6. **Export results.** Save the measured results as CSV for analysis and reproducibility.

## Metrics and interpretation

The interface reports image-derived measures such as gradient magnitude, an estimated lateral FWHM, similarity (NCC) to the 1540 m/s reference, and processing time. When both target and background regions are selected, it can also report contrast, CNR, generalized CNR, and ROI SNR. Metrics that require unavailable information, such as phase coherence or temporal resolution from a single acquisition, are marked unavailable.

ROI-based results depend on the regions selected by the user. The app does not claim to provide automatic phantom target annotations or a universally best speed. Interpret and report the metric definition, selected regions, tested speeds, and reference speed with each comparison.

## Screenshots

These screenshots show the speed selection and ROI interface, metric results, and beamformed image comparison.

### Sound-speed sweep and ROI selection
![Sound-speed sweep interface](screenshots/speed-sweep.png)

### Results table and metric plot
![Results and metric plot](screenshots/results.png)

### Beamformed image comparison
![Beamformed image comparison](screenshots/image-comparison.png)

## Data format and dataset

The EPFL dataset contains plane-wave raw RF acquisitions from a GE 11L-D probe and Verasonics Vantage system. The documented in-vitro acquisitions have 105 transmissions, 192 receive elements, and 2657 time samples per element. Matching acquisition settings provide probe geometry, steering angles, and sampling-time information needed for beamforming.

**The dataset is not included in this repository.** The local `in_vitro/` folder contains downloaded research data and is intentionally excluded, along with all build outputs. Obtain the data and settings from the [EPFL Zenodo record](https://zenodo.org/records/22936172) and follow its attribution and license terms. The interface screenshots include example phantom imagery derived from that dataset.

## Build

Requirements:

- CMake 3.21 or newer
- Qt 5 or Qt 6 with Widgets and Concurrent components
- A C++17 compiler
- Python with NumPy to import the EPFL `.npz` files

Build with CMake:

```sh
cmake -S . -B build
cmake --build build --config Release
```

Or open `UltrasoundWorkbench.pro` in Qt Creator. The repository contains source code and project files, not a packaged Windows installer.

## Repository contents

- `src/` — beamforming, signal processing, acquisition loading, and Qt user interface
- `tools/convert_epfl_npz.py` — conversion of EPFL NPZ acquisitions for the application
- `screenshots/` — application screenshots embedded above
- `Ultrasound_Workbench_Project_Overview.md` and `Ultrasound_Workbench_Complete_Source_Annotated.md` — project overview and annotated source reference
- `Ultrasound_Workbench_Phase_I_Report.docx` — Phase I project report
- `CMakeLists.txt` and `UltrasoundWorkbench.pro` — build definitions
