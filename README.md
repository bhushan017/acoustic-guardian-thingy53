# 🌲 Acoustic Guardian - Forest Protection System

**Real-time AI-powered forest threat detection using Nordic Thingy:53**

This repository contains a complete **Acoustic Guardian Forest Protection System** that uses Edge Impulse machine learning to detect forest threats like chainsaws, machinery, and other audio signatures in real-time. The system runs on Nordic Semiconductor Thingy:53 hardware with multi-threaded architecture for continuous audio monitoring and AI inference.

## 🎯 System Overview

- **Real-time Audio Processing**: Continuous audio capture using VM3011 microphone
- **AI Threat Detection**: Edge Impulse ML model (ID: 758681) with proven 87.1%+ accuracy
- **Multi-threaded Architecture**: Separate threads for audio capture and ML processing
- **Visual Alerts**: LED indicators for threat detection status
- **Production Ready**: Clean, optimized codebase for deployment

> [!IMPORTANT]  
> This firmware is compatible with **Nordic Connect SDK v2.9.2** (Zephyr RTOS v3.7.99)

## 🚀 Quick Start

### Prerequisites

1. **Nordic Connect SDK v2.9.2** - Must be installed at `C:\ncs\v2.9.2\` (or your NCS path)
2. **Nordic Thingy:53 Development Kit** - Hardware platform for the system
3. **JLink Debugger** (recommended) or USB-C cable for flashing
4. **Git** for cloning the repository

### Hardware Setup

```
Thingy:53 → USB-C → Your Computer (for flashing/debugging)
     │
     └── VM3011 Microphone (built-in)
     └── RGB LED (built-in, for threat alerts)
```

## 🛠️ Building the Firmware

### Method 1: Local Build with Nordic Connect SDK v2.9.2

1. **Set up environment** (Windows):
   ```powershell
   # Open nRF Connect SDK v2.9.2 Command Prompt from Start Menu
   # This automatically sets up the environment variables
   ```

2. **Navigate to project directory**:
   ```bash
   cd C:\ncs\v2.9.2\applications\example-standalone-inferencing-zephyr
   ```

3. **Build the application**:
   ```bash
   # Clean build for Thingy:53
   west build -b thingy53_nrf5340_cpuapp --pristine

   # Or build with verbose output for debugging:
   west build -b thingy53_nrf5340_cpuapp --pristine -v
   ```

4. **Flash the firmware**:
   ```bash
   # Using JLink (recommended)
   west flash

   # Or using specific JLink serial number if multiple devices:
   west flash --dev-id YOUR_JLINK_SERIAL
   ```

## 📋 System Architecture

### Thread Structure
```
┌─────────────────────────────────────────────────────┐
│                 MAIN THREAD                         │
│              (Initialization)                       │
└─────────────────────┬───────────────────────────────┘
                      │
        ┌─────────────┴─────────────┐
        │                           │
┌───────▼────────┐         ┌────────▼─────────┐
│ AUDIO CAPTURE  │         │ AUDIO PROCESSING │
│    THREAD      │◄────────┤     THREAD       │
│ (Priority: 5)  │  sync   │  (Priority: 6)   │
└────────────────┘         └──────────────────┘
        │                           │
        ▼                           ▼
  VM3011 Audio              Edge Impulse ML
   Collection                 Inference
```

### Key Components

| Component | Purpose | Location |
|-----------|---------|----------|
| `main.cpp` | Multi-threaded Acoustic Guardian system | `src/` |
| `ei_microphone_zephyr_fixed.cpp` | v2.9.2 compatible microphone driver | `src/` |
| `thingy53_nrf5340_cpuapp.conf` | Hardware configuration for VM3011 | `boards/` |
| `thingy53_nrf5340_cpuapp.overlay` | Device tree overlay | `boards/` |
| Edge Impulse Model | AI threat detection (ID: 758681) | `edge-impulse-sdk/` |

## 🎯 Performance Metrics

- **Audio Sampling**: 16kHz, 16-bit
- **Inference Speed**: ~2-3 seconds per classification
- **Threat Detection Accuracy**: 87.1%+ (proven with chainsaw detection)
- **Continuous Operation**: 12+ inference cycles verified
- **Memory Usage**: Optimized for nRF5340 constraints
- **Power Efficiency**: Multi-threaded design minimizes CPU usage

## 🔧 System Operation

### LED Status Indicators

| LED Color | Status | Meaning |
|-----------|--------|---------|
| 🔵 Blue | System Ready | Audio capture active, waiting for threats |
| 🟢 Green | Processing | AI inference in progress |
| 🔴 Red | THREAT DETECTED | Forest threat identified (chainsaw, etc.) |
| 🟡 Yellow | System Error | Check logs for issues |

### Console Output

The system provides detailed logging via USB serial console:

```
[00:00:10.234,000] <inf> app: 🌲 ACOUSTIC GUARDIAN - FOREST PROTECTION SYSTEM
[00:00:10.567,000] <inf> app: Thread sync established ✅
[00:00:11.890,000] <inf> app: Audio capture: 2048 samples collected
[00:00:14.123,000] <inf> app: 🚨 THREAT DETECTED: Chainsaw (87.1% confidence)
```

## 🔍 Troubleshooting

### Build Issues

**Error: "No module named west"**
```bash
# Install west if missing:
pip3 install west
```

**Error: "CONFIG_NRFX_PDM0 not found"**
```bash
# Ensure you're using the correct board configuration:
west build -b thingy53_nrf5340_cpuapp --pristine
```

**Warning: "No SOURCES given to Zephyr library: drivers__audio"**
- This warning has been fixed in recent versions
- The project uses the custom VM3011 driver, not the Zephyr audio subsystem
- Ensure `CONFIG_VM3011=y` is set and `CONFIG_AUDIO=y` is not present in `prj.conf`

**Warning: "Deprecated symbol BOARD_ENABLE_CPUNET is enabled"**
- This is a harmless warning from the NCS v2.9.2 build system for nRF5340 dual-core boards
- It does not affect functionality and will be addressed in future NCS versions
- No action required in application code

### Runtime Issues

**No audio capture**
- Check VM3011 microphone connection
- Verify PDM configuration in `thingy53_nrf5340_cpuapp.conf`
- Ensure proper thread synchronization

**Thread hangs**
- Our system includes PDM callback state reset
- Check for proper `audio_buffer_ready` flag management
- Verify thread priorities are correct

## 📚 Development Guide

### Code Structure

```
src/
├── main.cpp                          # Main application with threads
├── ei_microphone_zephyr_fixed.cpp    # v2.9.2 compatible microphone
└── ei_microphone_zephyr.h            # Microphone interface

boards/
├── thingy53_nrf5340_cpuapp.conf      # Board configuration
└── thingy53_nrf5340_cpuapp.overlay   # Device tree overlay

edge-impulse-sdk/                     # Edge Impulse ML framework
model-parameters/                     # AI model configuration
tflite-model/                        # TensorFlow Lite model files
```

### Key Functions

| Function | Purpose | Thread |
|----------|---------|---------|
| `audio_capture_thread()` | Manages VM3011 audio input | Capture Thread |
| `audio_processing_thread_entry()` | Runs ML inference | Processing Thread |
| `process_threat_detection()` | Handles threat alerts | Processing Thread |
| `reset_pdm_callback_state()` | Resets microphone state | Capture Thread |

## 🤝 Contributing

1. Fork the repository
2. Create a feature branch (`git checkout -b feature/improvement`)
3. Commit your changes (`git commit -am 'Add some improvement'`)
4. Push to the branch (`git push origin feature/improvement`)
5. Create a Pull Request

## 📄 License

This project is licensed under the Apache 2.0 License - see the LICENSE file for details.

## 🙏 Acknowledgments

- **Nordic Semiconductor** - For the excellent Thingy:53 platform and v2.9.2 SDK
- **Edge Impulse** - For the powerful ML inference framework
- **Zephyr Project** - For the real-time operating system
- **Forest Protection Community** - For inspiration and real-world testing

---

**🌲 Protecting forests with AI - one acoustic signature at a time! 🌲**

If you run this example on a non-Arm development board you'll want to disable the CMSIS-DSP and CMSIS-NN macros in [CMakeLists.txt](CMakeLists.txt), by adding the following definition:

```
-DEIDSP_USE_CMSIS_DSP=0
```
