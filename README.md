# Advanced LEGO Printer System (LPStudio)

A comprehensive CNC software ecosystem for controlling a custom LEGO-based 2D plotter. Built with a C/C++ motion core, custom G-code compiler, path generator, and a Windows/Linux/Android applications for ui.

## Demo & Print Quality

https://github.com

| Original Image | Generated Toolpath | Real LEGO Print Result |
| :---: | :---: | :---: |
| <img src="assets/rust_original.png" width="250" alt="Rust Original"> | <img src="assets/rust_contours.png" width="250" alt="Rust Contours"> | <img src="assets/rust_paper.jpg" width="250" alt="Rust Print"> |
| <img src="assets/arch_original.png" width="250" alt="Arch Original"> | *Skeletonization Mode* | <img src="assets/arch_paper.jpg" width="250" alt="Arch Print"> |


## Key Features (v2.0.0.0)

* **Trapezoidal Look-Ahead Planner:** Smooth acceleration and deceleration profiles across segments to minimize LEGO gear backlash and vibration.
* **Multi-Mode G-Code Generator (OpenCV):**
  * **Contour Mode:** Clean outer/inner boundary tracing.
  * **Infill Mode:** Fixed-step hatching for solid areas.
  * **Skeletonization Mode:** Single-line centerline extraction—ideal for crisp text and typography.
* **Low-Level BLE Driver (`LegoPrinterCore`):** Direct Bluetooth Low Energy communication with LEGO Control plus Hubs (powered up).
* **LPStudio:** Unified desktop interface for image preparation, G-code preview, manual jogging, and real-time console telemetry.
* **Configurable Hardware:** Flexible printer config for steps-per-mm, motor ports, speed, and acceleration tuning.

## Architecture

The project is split into modular, high-performance layers:
* `PrinterDriver` (C/C++): Thread-safe BLE protocol, motor control, and trapezoidal motion planner.
* `GcodeGenerator` (C/C++): Image vectorization, skeletonization, and G-code compilation.
* `Windows/LPStudio` (C#): Desktop control panel and visualizer.
* `LegoWirelessProtocol3` Firmware script executed on the LEGO Hub.
* `Android and Linux` (Kotlin/JNI): *In active development (legacy layout included in repo).*
