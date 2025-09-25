# Edge Impulse Zephyr Standalone Inferencing - AI Agent Instructions

## Project Overview
This is an Edge Impulse machine learning inference project for Zephyr RTOS, specifically designed for Nordic semiconductor platforms (Thingy53/nRF5340). The codebase implements real-time audio classification using Edge Impulse's C++ SDK with PDM microphone input.

## Architecture & Key Components

### Core Structure
- **`src/main.cpp`**: Main application with PDM audio collection, threading, and Edge Impulse classifier integration
- **`model-parameters/`**: Auto-generated Edge Impulse model metadata and variables
- **`edge-impulse-sdk/`**: Edge Impulse C++ SDK (auto-generated, do not modify)
- **`tflite-model/`**: TensorFlow Lite model files (auto-generated)
- **`prj.conf`**: Zephyr configuration enabling PDM, audio, GPIO, and memory settings

### Critical Design Patterns

#### Edge Impulse Integration
```cpp
// Always use this include pattern
#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "model-parameters/model_metadata.h"

// Model constants available:
EI_CLASSIFIER_RAW_SAMPLE_COUNT  // Total samples per inference window
EI_CLASSIFIER_SLICE_SIZE        // Samples per slice (for continuous mode)
EI_CLASSIFIER_FREQUENCY         // Sample rate (16kHz)
```

#### Audio Pipeline Architecture
1. **PDM Hardware Layer**: Direct nrfx_pdm API (not Zephyr DMIC wrapper)
2. **Dual Buffer System**: `pdm_buffer_temp[2][4000]` for continuous audio capture
3. **Slice Processing**: 4000-sample slices (0.25s) for real-time inference
4. **Threading**: Separate inference thread to prevent audio dropouts

#### Hardware-Specific Patterns
```cpp
// VM3011 microphone requires explicit enable pin control
#define MIC_ENABLE_PIN 25  // P0.25
gpio_pin_set_dt(&mic_enable, 1);  // Power on microphone

// PDM pin configuration for Thingy53
#define PDM_CLK_PIN    41  // P1.09 (32+9)
#define PDM_DIN_PIN    27  // P0.27
```

## Development Workflows

### Build Commands
```bash
# Standard Zephyr build for Thingy53
west build -b thingy53/nrf5340/cpuapp

# Clean rebuild (recommended after model updates)
west build -b thingy53/nrf5340/cpuapp --pristine

# Flash to device
west flash

# Monitor serial output
west attach
```

### Model Integration Workflow
1. Export C++ library from Edge Impulse Studio
2. Extract and replace: `edge-impulse-sdk/`, `model-parameters/`, `tflite-model/`
3. Update `model-parameters/model_metadata.h` constants if window size changed
4. Rebuild with `--pristine` flag

### Debugging Patterns
```cpp
// Enable detailed logging
LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

// Audio validation pattern
static void test_microphone_data(int16_t *data, size_t samples) {
    // Check for identical samples (hardware failure)
    // Validate audio range and variation
}

// Buffer content validation
LOG_INF("Slice buffer stats: sum_abs_100=%d, first=%d, last=%d", 
        sum_abs, slice_buffer[0], slice_buffer[SLICE_SIZE-1]);
```

## Critical Integration Points

### Edge Impulse Signal Callback Pattern
```cpp
static int microphone_signal_get_data(size_t offset, size_t length, float *out_ptr) {
    for (size_t i = 0; i < length; i++) {
        if (offset + i < buffer_size) {
            // Convert int16 to float [-1.0, 1.0]
            out_ptr[i] = (float)audio_buffer[offset + i] / 32768.0f;
        } else {
            out_ptr[i] = 0.0f;  // Zero padding
        }
    }
    return EIDSP_OK;
}
```

### Threading Synchronization
```cpp
// Non-blocking inference pattern
K_SEM_DEFINE(inference_sem, 0, 1);
K_MUTEX_DEFINE(slice_mutex);

// Fast slice copy, signal inference thread
memcpy(inference_slice, slice_buffer, sizeof(slice_buffer));
k_sem_give(&inference_sem);
```

## Project-Specific Conventions

### Memory Management
- Use static buffers for audio data (no dynamic allocation)
- Clear buffers with `memset()` after processing to prevent stale data
- Configure adequate heap: `CONFIG_HEAP_MEM_POOL_SIZE=65536`

### Error Handling
- Always check `EI_IMPULSE_ERROR` return values
- Validate hardware initialization before starting audio pipeline
- Implement fallback test audio generation for hardware failures

### Performance Patterns
- Separate audio collection from inference (threading)
- Use slice-based processing (250ms windows) for real-time response
- Minimize processing in PDM interrupt handler

## Testing & Validation

### Model Validation Pattern
```cpp
// Test known data patterns to isolate model vs implementation issues
signal_t signal = { .total_length = EI_CLASSIFIER_RAW_SAMPLE_COUNT, 
                   .get_data = &test_signal_callback };
EI_IMPULSE_ERROR res = run_classifier(&signal, &result, false);
```

### Hardware Validation
- Check GPIO readiness before configuration
- Verify PDM buffer reception with hash-based content validation
- Monitor for identical inference results (indicates broken classifier state)

## Common Issues & Solutions

### Identical Inference Results
- Indicates stale classifier internal state
- Solution: Verify `run_classifier_init()` called once
- Check that audio data is actually changing between inferences

### PDM Audio Failures
- VM3011 requires enable pin control
- Use direct nrfx_pdm API, not Zephyr DMIC wrapper
- Verify clock domain initialization: `nrfx_clock_start(NRF_CLOCK_DOMAIN_HFCLKAUDIO)`

### Memory/Linking Issues
- Avoid multiple includes of model headers across files
- Use `extern` declarations for cross-file model access
- Model variables are auto-generated - never modify manually
