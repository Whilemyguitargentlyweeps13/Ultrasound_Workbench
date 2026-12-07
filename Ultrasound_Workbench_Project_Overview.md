# Ultrasound Workbench — Project Overview

## Project title

**Ultrasound Workbench: Comparing Plane-Wave Ultrasound Reconstructions Across Assumed Speeds of Sound**

*Add the student name, registration number, department, guide name and designation to the title slide.*

## Abstract

Ultrasound scanners convert echoes received by many transducer elements into an image using a process called beamforming. Beamforming must assume how fast sound travels through the imaged material. A conventional default of **1540 m/s** is commonly used for soft tissue, but actual sound speed varies between tissues and phantom materials. When the assumed speed differs from the effective speed along the sound path, echoes may be aligned at the wrong times. This can affect image sharpness, contrast, target shape and position.

This project develops a desktop research application that imports one raw plane-wave ultrasound acquisition in NPZ format and reconstructs it using delay-and-sum (DAS) beamforming. It always creates a **1540 m/s reference image**, then reconstructs the same acquisition at user-selected alternative speeds. The images can be compared visually and, when target and background regions are marked, evaluated using image-quality measurements. Results are presented in a table and graph and can be exported as CSV.

The application is intended as an exploratory tool for studying how the assumed beamforming speed affects measured image quality in a selected dataset. It does not determine the true speed of sound throughout a person’s body, make a diagnosis, or establish that one speed is universally best.

### Keywords

Ultrasound; plane-wave imaging; raw RF data; delay-and-sum beamforming; speed of sound; image quality; sound-speed optimization; CIRS phantom.

## Problem statement

Ultrasound beamforming uses the assumed speed of sound to calculate when echoes from each receive element should be combined. If this assumption is inaccurate for the material being imaged, the resulting delays can misalign the echoes and alter the reconstructed image. Although **1540 m/s** is a widely used reference value, it does not represent every tissue or phantom material. Researchers need a practical way to compare reconstructions made from the same raw acquisition at different assumed speeds and examine how those choices affect defined image-quality measurements. The project addresses this by building a desktop workbench for importing a single raw plane-wave acquisition, reconstructing a mandatory 1540 m/s reference and user-selected candidate speeds, displaying the images, measuring selected metrics, and exporting results for further analysis.

## Literature survey

| Study | Focus and finding | Relevance to this project |
|---|---|---|
| Rau et al., 2021, *Speed-of-sound imaging using diverging waves* | Compared plane and diverging wave approaches for sound-speed imaging. In the tested breast phantom, the diverging-wave approach improved reported contrast for the studied inclusions. | Shows that sound-speed estimation and image quality depend on acquisition and reconstruction choices; results should be evaluated on appropriate phantom targets. [Paper](https://doi.org/10.1007/s11548-021-02426-w) |
| Bottenus et al., 2021, *Histogram Matching for Visual Ultrasound Image Comparison* | Discussed common image-quality metrics and how changes in display range can bias comparisons. It describes contrast, CNR, gCNR and FWHM as metrics suited to different image properties. | Supports comparing images under consistent display conditions and using more than one metric. [Paper PDF](https://lab.prd.vanderbilt.edu/beamlab/wp-content/uploads/sites/191/2024/04/bottenus_2021.pdf) |
| Asl et al., 2023, *Plane wave ultrasound imaging using compressive sensing and minimum variance beamforming* | Proposed combining compressive sensing and minimum-variance beamforming to improve plane-wave image quality, including contrast and resolution. | Demonstrates that image quality can be assessed quantitatively on plane-wave phantom acquisitions. It studies a different beamforming approach from this project’s DAS speed sweep. [Paper](https://doi.org/10.1016/j.ultras.2022.106838) |
| *Analytical estimation of beamforming speed-of-sound using transmission geometry*, 2023 | Estimated beamforming sound speed using spatial shifts between images reconstructed from different transmissions. The study reported improved lateral resolution and scatterer localization in its experiments. | Shows that estimating sound speed is an active research problem and that image changes across assumed speeds can contain useful information. [Paper](https://doi.org/10.1016/j.ultras.2023.107069) |
| Ahmed and Trahey, 2024, *Spatial Ambiguity Correction in Coherence-Based Average Sound Speed Estimation* | Addressed the fact that changing assumed speed can move echoes spatially, so directly comparing the same image pixel may compare different scatterers. Their study evaluated corrections using simulations and phantom data. | A caution for interpreting a simple speed sweep: spatial shifts can affect comparisons across speeds. [Paper](https://doi.org/10.1109/TUFFC.2024.3440832) |
| Schlunk and Byram, 2024, *Expanding generalized contrast-to-noise ratio into a clinically relevant measure of lesion detectability by considering size and spatial resolution* | Examined the role of target size and spatial resolution in lesion detectability, building on gCNR. | Supports reporting detectability and resolution together rather than choosing a speed from one metric alone. [Paper](https://doi.org/10.1117/1.JMI.11.5.057001) |
| Rodriguez-Molares et al., *The generalized contrast-to-noise ratio: a formal definition for lesion detectability*, published in *IEEE TUFFC* | Defined gCNR through the overlap of target and background intensity distributions. It is designed to be less sensitive than conventional CNR to changes in display dynamic range. | Provides the theoretical basis for gCNR, while also emphasizing that resolution must be considered alongside detectability. [Paper](https://pmc.ncbi.nlm.nih.gov/articles/PMC8354776/) |

### What the literature means for this project

The papers support evaluating beamforming through clearly defined tasks and measurements. They do **not** support treating any single metric as a universal measure of image quality. A speed that improves the contrast of a cyst-like inclusion may not be the speed that gives the narrowest point-target response. The selected target, background, acquisition and measurement method all influence the result.

## Existing system and drawbacks

A typical ultrasound workflow converts element-level echo recordings into an image using beamforming. The system needs assumptions about the probe geometry, sampling timing, transmit sequence and sound speed. A common conventional default is **1540 m/s**, but the actual speed can vary with tissue and material.

Commercial ultrasound machines may also provide manufacturer-specific imaging or correction features. Their availability depends on the model and configuration, so this project should not claim that every Philips or GE scanner uses only one setting or lacks sound-speed correction.

For the project’s baseline comparison, a fixed-speed reconstruction has these limitations:

- It does not show how the same raw acquisition would look under alternative speed assumptions.
- It does not directly compare speed-dependent image measurements in one workflow.
- A visually sharper image is not automatically a quantitatively better image; the task and target matter.
- A single metric can be misleading. For example, contrast can change with display transformations, and a narrow image feature is meaningful as resolution only when the target and spatial calibration are appropriate.
- Comparing image pixels across different speeds can be affected by apparent shifts in target position.

The workbench addresses the comparison workflow. It does not replace scanner calibration or establish local tissue sound-speed values.

## Proposed solution

### Slide 1 — Import and reference reconstruction

1. The user imports **one raw RF NPZ acquisition**.
2. The application converts the NPZ data into its internal format using a Python helper.
3. The application reconstructs the acquisition using DAS at **1540 m/s**.
4. The reference image is shown before the user compares candidate speeds.

### Slide 2 — Candidate-speed comparison

1. The user selects how many candidate speeds to evaluate.
2. The user enters distinct speeds in numeric selectors.
3. The application reconstructs the same acquisition at each candidate speed.
4. The user can view the reconstructions side by side or in the image-comparison page.
5. When the acquisition has identifiable regions, the user marks a target and a separate background region.

### Slide 3 — Measurement and export

1. The application calculates available measurements for the reference and candidate reconstructions.
2. Results appear in a table and a graph against assumed speed.
3. The user interprets the graph using a chosen task: for example, cyst detectability or point-target sharpness.
4. The table can be exported as CSV for spreadsheet analysis or reporting.

## Proposed architecture

    Raw acquisition (.npz)
            │
            ▼
    NPZ conversion helper
      - reads channel data
      - applies/imports acquisition settings
      - writes internal RF container
            │
            ▼
    C++ dataset loader
            │
            ▼
    RF-to-IQ processing
            │
            ▼
    DAS beamformer at each assumed speed
            ├── mandatory 1540 m/s reference
            └── user-selected candidate speeds
            │
            ▼
    Envelope and image display processing
            ├── Reference image
            ├── Speed comparison gallery
            └── ROI selection
            │
            ▼
    Metric calculation
            ├── Table
            ├── Metric-versus-speed graph
            └── CSV export

### Main components

- **Qt desktop interface:** import, speed selection, ROI selection, results table, plot and image comparison.
- **Python NPZ helper:** translates a supported EPFL-style NPZ acquisition to the C++ loader’s expected format.
- **C++ dataset loader:** reads the intermediate RF/IQ container.
- **C++ beamformer:** computes travel-time delays using probe geometry and the assumed speed, then combines delayed channel samples.
- **Image processing:** creates a displayable envelope image and scan-converts it.
- **Metrics and reporting:** evaluates image-level and ROI-based metrics and presents results.

### Dataset context

The dataset is described as containing 20,431 acquisitions: 20,121 in vivo acquisitions from 16 volunteers and 310 in vitro acquisitions of a CIRS multi-tissue phantom. The RF data layout is described as 105 plane-wave transmissions, 192 receive elements and 2,657 time samples per element. Thus, one imported file represents one acquisition—not one entire volunteer or the whole dataset. [Dataset paper](https://pmc.ncbi.nlm.nih.gov/articles/PMC13629339/), [EPFL dataset page](https://www.epfl.ch/labs/lts5/research/us/epfl-ultrafast-ultrasound-datasets/)

## Metrics and ranking

### Metrics currently represented in the application

| Metric | What it indicates | Direction generally preferred | Needs target/background ROIs? | Important caveat |
|---|---|---:|---:|---|
| **Target/background contrast (dB)** | Difference between the selected target and background brightness levels. | Depends on whether the target is expected to be dark or bright. | Yes | Interpretation depends on which region is target and how the contrast sign is defined. |
| **CNR** | Difference in ROI means relative to their variability. | Usually higher magnitude | Yes | Sensitive to image scaling and processing; report the formula and data representation used. |
| **gCNR** | How separable the target and background intensity distributions are, based on histogram overlap. | Higher, up to 1 | Yes | A value of 1 is the upper bound. If it appears for many cases, inspect the ROI samples, histogram bins and implementation. |
| **ROI SNR / speckle SNR** | A signal-to-variation ratio computed from an image region. | Usually higher | Yes | The current implementation calculates a background-region statistic. It is not a measurement of scanner electronics noise. |
| **NCC vs 1540 m/s** | Similarity of the candidate image to the reference image. | Higher means more similar. | No | Similarity is not quality. An image can be different from 1540 m/s without being better or worse. |
| **Gradient magnitude** | Average local brightness change; a rough sharpness indicator. | Often higher, but not always better. | No | Noise and artifacts can also increase gradients. |
| **Lateral FWHM estimate** | Width of a peak at half its maximum, estimated from an image row. | Lower for a valid point-target measurement. | No, but needs a suitable point target. | The current implementation uses a center-row peak estimate and fixed image-width scaling. Without a known point target and validated spatial calibration, it is not a definitive resolution measurement. |
| **Phase coherence** | Alignment of channel signal phases after applying delays. | Higher for a coherent target. | No | Depends on valid channel-phase data, timing and ROI/task. It is not a universal quality score. |
| **Runtime** | Time required for a reconstruction/measurement. | Lower is faster. | No | This is computational performance, not image quality. |

The scientific definition of gCNR is based on the overlap between the target and background intensity distributions. The cited work explains why conventional contrast and CNR can be affected by dynamic-range changes, and why gCNR should be considered alongside spatial resolution. [gCNR paper](https://pmc.ncbi.nlm.nih.gov/articles/PMC8354776/)

### Metrics not currently measured

- **Temporal resolution:** The current workflow imports and compares one acquisition; it does not evaluate a sequence of changing scenes or motion. Temporal resolution is not provided by the current speed sweep.
- **True local sound speed:** The app tests assumed beamforming speeds. It does not create a calibrated map of the true local sound speed.
- **System SNR:** The displayed ROI-derived statistic is not a scanner/electronics noise measurement.
- **Automatically validated point-target resolution:** The present FWHM calculation is an image-derived estimate and requires validation against a known target and spatial calibration.

### How to say which speed is “best”

There is no single best speed unless the **image-quality task and primary metric are chosen first**.

- For an anechoic or hypoechoic cyst-like target, evaluate target/background contrast and gCNR, with suitable ROIs.
- For a point-target phantom, evaluate lateral and axial FWHM from known point targets, with calibrated distances.
- For coherent structures, phase or spatial coherence may be useful if the channel data, timing and coherence method have been validated.
- Use NCC only to state how similar a candidate is to the 1540 m/s reference.
- Treat gradient magnitude and runtime as supporting information, not stand-alone image-quality proof.

A defensible result would read: **“For this acquisition, selected ROI and stated metric, candidate speed X produced the highest gCNR among the tested speeds, while the resolution metric was Y.”** Avoid saying “X is the true sound speed” or “X is best for all tissue.”

### Ranking approach to propose

1. **Choose the task and primary metric before looking at the results.**
2. **Keep ROI coordinates and image display scaling consistent** across all speed settings.
3. **Rank only on the primary metric** for that task. Show secondary metrics alongside it.
4. Show the full speed-versus-metric curve, not just the winner.
5. If combining metrics into a score, normalize each metric, define its direction and weights in advance, and disclose the formula. Do not combine values with incompatible units directly.
6. Treat the 1540 m/s result as the baseline reference, not guaranteed ground truth.

**Current implementation status:** The application calculates and displays per-speed metrics, but it does not currently calculate a validated composite score or scientifically justified automatic “best speed” recommendation.

## Project status

### Present in the application code

- Qt desktop interface with import, speed comparison, results and image-comparison pages.
- Import workflow for one EPFL-style raw RF NPZ file through a Python conversion helper.
- Fixed **1540 m/s** reference reconstruction.
- User-selected candidate speeds with duplicate-speed checks.
- C++ IQ processing, DAS beamforming, envelope generation and scan conversion.
- Image gallery, results table, metric plot and CSV export.
- Target and background ROI interaction.
- Calculations for contrast, CNR, gCNR, ROI SNR, NCC, gradient magnitude, lateral FWHM estimate, phase coherence and runtime.

### Important limitations to resolve before presenting results as validated

- The current measurement handler requires both target and background regions to run, although some on-screen text describes them as optional.
- The README states that temporal resolution is unavailable in the single-acquisition workflow.
- The NPZ import currently passes acquisition settings such as sample rate, center frequency, pitch and sound speed directly to the helper. These assumptions need to be checked against the specific acquisition.
- The beamformer currently sets per-transmission initial times to zero. Dataset timing files/settings therefore need to be checked before interpreting depth, localization or speed-dependent metric results.
- The current FWHM calculation is an estimate, not a validated point-target resolution measurement.
- The gCNR and SNR implementations should be validated on known inputs and regions, especially if gCNR repeatedly reaches 1 or SNR is unavailable.
- The NPZ helper requires Python and NumPy. A self-contained Windows package is separate work; project documentation says packaging remains outstanding.
- The project documentation inspected does not establish that a formal validation study has been completed against known target dimensions and phantom sound speed.

### Safe status statement for a presentation

> “The current application provides an end-to-end prototype for importing supported raw RF data, reconstructing 1540 m/s and candidate-speed images, comparing selected image metrics, and exporting results. Validation of acquisition timing, metric behavior and phantom ground truth is the next research stage.”

## Implementation plan

### Phase 1 — Dataset and acquisition validation

- Select representative phantom acquisitions with known target types.
- Confirm the NPZ data shape, angle ordering, channel count, sampling frequency and time-zero convention.
- Verify the probe geometry and steering angles against the dataset’s acquisition settings.
- Confirm what target labels or known phantom dimensions are available for each selected file.

### Phase 2 — Beamformer validation

- Compare a known acquisition’s reconstructed image with an established reference reconstruction where available.
- Verify how assumed speed changes the calculated transmit and receive delays.
- Check that image position and spatial scale are consistent across speeds.
- Record processing time and memory use for an acquisition.

### Phase 3 — Measurement validation

- Test target/background metrics using known phantom regions.
- Test gCNR with distributions that should overlap and distributions that should be separate.
- Validate the FWHM measurement on a known point target, separately by depth and direction if required.
- Define what phase-coherence number represents and confirm whether it should be averaged over the whole image or a selected region.
- Label unavailable measurements clearly rather than presenting a misleading numeric value.

### Phase 4 — Ranking and interpretation

- Define one primary task per evaluation, such as cyst detectability or point-target resolution.
- Decide metric direction and ranking rule in advance.
- Report the full speed sweep and reference result.
- If creating a combined score later, document the normalization and weights and test whether rankings remain stable under reasonable changes.

### Phase 5 — Packaging and reproducibility

- Make the Windows package include the executable, required Qt libraries, Python runtime and NumPy dependencies.
- Verify that it can run on a clean Windows machine without internet access.
- Export enough acquisition and settings metadata with each result for reproducibility.

## Conclusion

The Ultrasound Workbench is a research prototype for studying how changing the **assumed beamforming speed** changes reconstructions made from the same raw ultrasound data. It uses 1540 m/s as a mandatory reference and compares user-selected candidate speeds through images, metrics, graphs, and CSV export.

The workbench can support controlled comparisons when the acquisition settings and measurement regions are correct. A speed should only be described as best **for a specific target, acquisition and chosen metric**. More validation is needed before interpreting the rankings as true sound-speed estimates or calibrated resolution results. In vitro phantom results can support conclusions about those phantom acquisitions; they do not automatically generalize to every organ, person or scanner.

## References

1. Rau, R., Schweizer, D., Vishnevskiy, V., & Goksel, O. (2021). “Speed-of-sound imaging using diverging waves.” *International Journal of Computer Assisted Radiology and Surgery*, 16, 1201–1211. [https://doi.org/10.1007/s11548-021-02426-w](https://doi.org/10.1007/s11548-021-02426-w)
2. Bottenus, N. (2021). “Histogram Matching for Visual Ultrasound Image Comparison.” *IEEE Transactions on Ultrasonics, Ferroelectrics, and Frequency Control*, 68(5). [Paper PDF](https://lab.prd.vanderbilt.edu/beamlab/wp-content/uploads/sites/191/2024/04/bottenus_2021.pdf)
3. Asl, B. M., et al. (2023). “Plane wave ultrasound imaging using compressive sensing and minimum variance beamforming.” *Ultrasonics*, 127, 106838. [https://doi.org/10.1016/j.ultras.2022.106838](https://doi.org/10.1016/j.ultras.2022.106838)
4. “Analytical estimation of beamforming speed-of-sound using transmission geometry.” (2023). *Ultrasonics*, 134, 107069. [https://doi.org/10.1016/j.ultras.2023.107069](https://doi.org/10.1016/j.ultras.2023.107069)
5. Ahmed, R., & Trahey, G. E. (2024). “Spatial Ambiguity Correction in Coherence-Based Average Sound Speed Estimation.” *IEEE Transactions on Ultrasonics, Ferroelectrics, and Frequency Control*, 71(10), 1244–1254. [https://doi.org/10.1109/TUFFC.2024.3440832](https://doi.org/10.1109/TUFFC.2024.3440832)
6. Schlunk, S., & Byram, B. (2024). “Expanding generalized contrast-to-noise ratio into a clinically relevant measure of lesion detectability by considering size and spatial resolution.” *Journal of Medical Imaging*, 11(5), 057001. [https://doi.org/10.1117/1.JMI.11.5.057001](https://doi.org/10.1117/1.JMI.11.5.057001)
7. Rodriguez-Molares, A., et al. “The generalized contrast-to-noise ratio: a formal definition for lesion detectability.” *IEEE Transactions on Ultrasonics, Ferroelectrics, and Frequency Control*, 67(4), 745–759. [Paper](https://pmc.ncbi.nlm.nih.gov/articles/PMC8354776/)
8. Viñals, R., & Thiran, J.-P. (2026). “A multi-anatomical in vivo and in vitro ultrafast ultrasound dataset: 20,431 acquisitions with 105 plane waves using the GE 11L-D probe and a Vantage system.” *Data in Brief*, 69, 113259. [Dataset paper](https://pmc.ncbi.nlm.nih.gov/articles/PMC13629339/)

*Paper summaries and dataset specifications are based on the linked publications and EPFL dataset information.*