/* Edge Impulse Microphone Driver using direct nRFx PDM API v3.8 - v2.9.2 Compatible */
#include "ei_microphone_zephyr.h"
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>
#include <nrfx_pdm.h>
#include <string.h>

LOG_MODULE_REGISTER(ei_microphone_zephyr, LOG_LEVEL_DBG);

// Audio configuration matching Edge Impulse requirements - O(1) constants
#define AUDIO_SAMPLING_FREQUENCY    16000
#define AUDIO_SAMPLE_BIT_WIDTH      16
#define AUDIO_CHANNELS              1

// PDM configuration for VM3011 microphone - O(1) constants  
#define PDM_CLK_PIN                 41  // P1.9 (32 + 9)
#define PDM_DIN_PIN                 27  // P0.27
#define VM3011_ENABLE_PIN           25  // P0.25

/** Microphone sample type - O(1) space complexity per sample */
typedef int16_t microphone_sample_t;

/** Status and control struct for inferencing - O(1) space complexity */
typedef struct {
    int16_t *buffers[2];
    uint8_t buf_select;
    uint8_t buf_ready;
    uint32_t buf_count;
    uint32_t n_samples;
} inference_t;

// Global variables - O(1) space complexity
static inference_t inference;
static bool is_recording = false;
// v2.9.2: Use same pattern as VM3011 driver for compatibility
static const nrfx_pdm_t pdm_instance = {
    .p_reg        = NRF_PDM0,
    .drv_inst_idx = 0,
};

// GPIO for VM3011 enable - O(1) space complexity
static const struct gpio_dt_spec vm3011_enable = {
    .port = DEVICE_DT_GET(DT_NODELABEL(gpio0)),
    .pin = VM3011_ENABLE_PIN,
    .dt_flags = GPIO_ACTIVE_HIGH
};

/**
 * @brief PDM event handler for audio data collection
 * Time complexity: O(1) per event - constant time per callback
 * Space complexity: O(1) - no additional space allocation
 */
static void pdm_event_handler(nrfx_pdm_evt_t const *p_evt) {
    LOG_INF("DEBUG: PDM event handler called! error=%d", p_evt->error);
    
    if (p_evt->error != NRFX_PDM_NO_ERROR) {
        LOG_ERR("PDM error: %d", p_evt->error);
        return;
    }
    
    if (p_evt->buffer_requested && is_recording) {
        LOG_INF("DEBUG: PDM buffer requested, is_recording=%d", is_recording);
        // Provide next buffer for continuous recording - O(1) operation
        int16_t *next_buffer = inference.buffers[1 - inference.buf_select];
        nrfx_err_t err = nrfx_pdm_buffer_set(&pdm_instance, next_buffer, (uint16_t)inference.n_samples);
        if (err != NRFX_SUCCESS) {
            LOG_ERR("Failed to set PDM buffer: %d", err);
        } else {
            LOG_INF("DEBUG: Next PDM buffer set successfully");
        }
    }
    
    if (p_evt->buffer_released) {
        LOG_INF("DEBUG: PDM buffer released - audio data ready!");
        // Buffer filled with audio data - O(1) operation
        inference.buf_ready = 1;
        inference.buf_select = 1 - inference.buf_select;  // Swap buffers
        LOG_INF("DEBUG: Audio buffer ready, samples: %d, buf_select=%d", 
               inference.n_samples, inference.buf_select);
    }
}

/**
 * @brief Initialize microphone with direct nRFx PDM API v3.8
 * Time complexity: O(1) - constant time GPIO and PDM initialization
 * Space complexity: O(1) - no dynamic allocation during init
 */
bool ei_microphone_init(void) {
    LOG_INF("Initializing Edge Impulse microphone with direct nRFx PDM v3.8");
    
    // Initialize VM3011 enable GPIO - O(1) operation
    if (!device_is_ready(vm3011_enable.port)) {
        LOG_ERR("VM3011 enable GPIO not ready");
        return false;
    }
    
    int ret = gpio_pin_configure_dt(&vm3011_enable, GPIO_OUTPUT_ACTIVE);
    if (ret < 0) {
        LOG_ERR("Failed to configure VM3011 enable pin: %d", ret);
        return false;
    }
    
    // Enable VM3011 microphone power - O(1) operation
    gpio_pin_set_dt(&vm3011_enable, 1);
    k_msleep(100);  // Allow VM3011 to stabilize
    LOG_INF("VM3011 microphone power enabled");
    
    // Configure nRFx PDM parameters for VM3011 - O(1) operation
    nrfx_pdm_config_t pdm_config = {
        .mode = NRF_PDM_MODE_MONO,
        .edge = NRF_PDM_EDGE_LEFTFALLING,
        .clk_pin = PDM_CLK_PIN,
        .din_pin = PDM_DIN_PIN,
        .clock_freq = NRF_PDM_FREQ_1280K,  // Optimal for VM3011
        .gain_l = NRF_PDM_GAIN_MAXIMUM,
        .gain_r = NRF_PDM_GAIN_MAXIMUM,
        .interrupt_priority = 6,
        .ratio = NRF_PDM_RATIO_80X,        // 16kHz output from 1.28MHz clock
        .skip_gpio_cfg = false,
        .skip_psel_cfg = false
    };
    
    // Initialize PDM with instance-based API v3.8 - O(1) operation
    nrfx_err_t err = nrfx_pdm_init(&pdm_instance, &pdm_config, pdm_event_handler);
    if (err != NRFX_SUCCESS) {
        LOG_ERR("Failed to initialize nRFx PDM: %d", err);
        return false;
    }
    
    LOG_INF("nRFx PDM v3.8 initialized successfully");
    return true;
}

/**
 * @brief Start microphone inference with optimized audio collection  
 * Time complexity: O(1) for setup + O(t) for collection time, not O(n) for samples
 * Space complexity: O(n) - allocates buffers for n samples
 */
bool ei_microphone_inference_start(uint32_t n_samples, float interval_ms) {
    LOG_INF("Starting microphone inference: %d samples", n_samples);
    
    // Allocate inference buffers - O(n) space complexity
    inference.buffers[0] = (int16_t *)k_malloc(n_samples * sizeof(microphone_sample_t));
    if (inference.buffers[0] == nullptr) {
        LOG_ERR("Failed to allocate inference buffer 0");
        return false;
    }
    
    inference.buffers[1] = (int16_t *)k_malloc(n_samples * sizeof(microphone_sample_t));
    if (inference.buffers[1] == nullptr) {
        LOG_ERR("Failed to allocate inference buffer 1");
        k_free(inference.buffers[0]);
        return false;
    }
    
    // Initialize inference state - O(1) operation
    inference.buf_select = 0;
    inference.buf_ready = 0;
    inference.buf_count = 0;
    inference.n_samples = n_samples;
    is_recording = true;
    
    // Clear buffers to ensure clean start - O(n) operation but necessary
    memset(inference.buffers[0], 0, n_samples * sizeof(microphone_sample_t));
    memset(inference.buffers[1], 0, n_samples * sizeof(microphone_sample_t));
    
    // Set initial PDM buffer - O(1) operation  
    // Ensure buffer size fits in uint16_t for nRFx API
    if (n_samples > UINT16_MAX) {
        LOG_ERR("Buffer size %d exceeds maximum %d", n_samples, UINT16_MAX);
        k_free(inference.buffers[0]);
        k_free(inference.buffers[1]);
        return false;
    }
    
    nrfx_err_t err = nrfx_pdm_buffer_set(&pdm_instance, inference.buffers[0], (uint16_t)n_samples);
    if (err != NRFX_SUCCESS) {
        LOG_ERR("Failed to set PDM buffer: %d", err);
        k_free(inference.buffers[0]);
        k_free(inference.buffers[1]);
        return false;
    }
    
    // Start PDM recording - O(1) operation
    LOG_INF("DEBUG: About to call nrfx_pdm_start()...");
    err = nrfx_pdm_start(&pdm_instance);
    LOG_INF("DEBUG: nrfx_pdm_start() returned: %d (SUCCESS=0)", err);
    
    if (err != NRFX_SUCCESS) {
        LOG_ERR("Failed to start PDM: %d", err);
        k_free(inference.buffers[0]);
        k_free(inference.buffers[1]);
        return false;
    }
    
    LOG_INF("DEBUG: PDM started successfully, waiting for buffer...");
    
    // Wait for first buffer to be ready - O(1) amortized (event-driven)
    uint32_t timeout_ms = (uint32_t)(interval_ms * 2.0f);  // Allow extra time
    uint32_t start_time = k_uptime_get_32();
    
    LOG_INF("DEBUG: Timeout set to %u ms, starting wait loop...", timeout_ms);
    
    uint32_t loop_count = 0;
    while (!inference.buf_ready && is_recording) {
        loop_count++;
        if (loop_count % 100 == 0) {  // Log every 100ms
            LOG_INF("DEBUG: Wait loop #%u, buf_ready=%d, is_recording=%d", 
                   loop_count, inference.buf_ready, is_recording);
        }
        
        if (k_uptime_get_32() - start_time > timeout_ms) {
            LOG_ERR("Timeout waiting for audio data after %u loops", loop_count);
            ei_microphone_inference_end();
            return false;
        }
        k_sleep(K_MSEC(1));  // Minimal sleep for efficiency
    }
    
    LOG_INF("Audio collection started successfully");
    return true;
}

/**
 * @brief Check if microphone is recording
 * Time complexity: O(1) - simple boolean check
 * Space complexity: O(1) - no additional memory
 */
bool ei_microphone_inference_is_recording(void) {
    return is_recording;
}

/**
 * @brief Get inference data with optimized int16 to float conversion
 * Time complexity: O(length) - linear in requested data length, unavoidable  
 * Space complexity: O(1) - no additional allocation, in-place conversion
 */
int ei_microphone_inference_get_data(size_t offset, size_t length, float *out_ptr) {
    if (!inference.buf_ready) {
        LOG_ERR("Inference buffer not ready");
        return -1;
    }
    
    if (offset + length > inference.n_samples) {
        LOG_ERR("Requested data exceeds buffer size: offset=%zu, length=%zu, samples=%d", 
                offset, length, inference.n_samples);
        return -1;
    }
    
    // Convert int16 to float with optimized scaling - O(length) time complexity
    const float scale_factor = 1.0f / 32768.0f;
    for (size_t i = 0; i < length; i++) {
        out_ptr[i] = (float)inference.buffers[inference.buf_select][offset + i] * scale_factor;
    }
    
    return 0;
}

/**
 * @brief Reset inference buffers for next collection cycle
 * Time complexity: O(1) - simple state reset
 * Space complexity: O(1) - no memory allocation/deallocation
 */
void ei_microphone_inference_reset_buffers(void) {
    inference.buf_ready = 0;
    inference.buf_count = 0;
    // Note: Keep buffers allocated for reuse to avoid O(n) malloc/free cycles
}

/**
 * @brief End microphone inference with proper cleanup
 * Time complexity: O(1) - constant cleanup operations
 * Space complexity: O(-n) - frees allocated memory, reduces memory footprint
 */
bool ei_microphone_inference_end(void) {
    LOG_INF("Ending microphone inference");
    
    is_recording = false;
    
    // Stop PDM recording - O(1) operation
    nrfx_err_t err = nrfx_pdm_stop(&pdm_instance);
    if (err != NRFX_SUCCESS) {
        LOG_WRN("Failed to stop PDM: %d", err);
    }
    
    // Free inference buffers to prevent memory leaks - O(1) operations
    if (inference.buffers[0] != nullptr) {
        k_free(inference.buffers[0]);
        inference.buffers[0] = nullptr;
    }
    
    if (inference.buffers[1] != nullptr) {
        k_free(inference.buffers[1]);  
        inference.buffers[1] = nullptr;
    }
    
    // Reset inference state - O(1) operation
    inference.buf_ready = 0;
    inference.buf_count = 0;
    
    LOG_INF("Microphone inference ended successfully");
    return true;
}