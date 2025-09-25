/* Edge Impulse Microphone Driver - v2.9.2 Compatible with VM3011 */
#include "ei_microphone_zephyr.h"
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <zephyr/audio/dmic.h>
#include <nrfx_pdm.h>
#include "edge-impulse-sdk/dsp/numpy.hpp"

LOG_MODULE_REGISTER(ei_microphone_zephyr, LOG_LEVEL_DBG);

// Audio configuration matching Edge Impulse requirements
#define AUDIO_SAMPLING_FREQUENCY    16000
#define AUDIO_SAMPLE_BIT_WIDTH      16
#define AUDIO_CHANNELS              1
#define AUDIO_DSP_SAMPLE_BUFFER_SIZE 4096

// PDM configuration for VM3011 microphone  
#define PDM_CLK_PIN                 41  // P1.9 (32 + 9)
#define PDM_DIN_PIN                 27  // P0.27

/** Microphone sample type */
typedef int16_t microphone_sample_t;

/** Status and control struct for inferencing */
typedef struct {
    int16_t *buffers[2];
    uint8_t buf_select;
    uint8_t buf_ready;
    uint32_t buf_count;
    uint32_t n_samples;
} inference_t;

// Global variables
static inference_t inference;
static bool is_recording = false;
static const struct device *dmic_dev;
static int16_t pdm_buffer_temp[2][AUDIO_DSP_SAMPLE_BUFFER_SIZE] = {0};

/**
 * @brief      Initialize microphone
 */
bool ei_microphone_init(void) {
    LOG_INF("Initializing Edge Impulse microphone interface");
    
    // Get VM3011 device
    mic_dev = DEVICE_DT_GET(DT_ALIAS(mic0));
    if (!device_is_ready(mic_dev)) {
        LOG_ERR("Microphone device not ready");
        return false;
    }
    
    // Configure DMIC
    struct dmic_cfg cfg = {0};
    struct pcm_stream_cfg stream_cfg = {0};
    
    stream_cfg.pcm_rate = AUDIO_SAMPLING_FREQUENCY;
    stream_cfg.bit_depth = AUDIO_SAMPLE_BIT_WIDTH;
    
    cfg.streams = &stream_cfg;
    cfg.channel.req_num_streams = 1;
    
    int ret = dmic_configure(mic_dev, &cfg);
    if (ret < 0) {
        LOG_ERR("Failed to configure DMIC: %d", ret);
        return false;
    }
    
    LOG_INF("Microphone initialized successfully");
    return true;
}

/**
 * @brief      Start microphone inference
 */
bool ei_microphone_inference_start(uint32_t n_samples, float interval_ms) {
    LOG_INF("Starting microphone inference: %d samples", n_samples);
    
    // Allocate inference buffers
    inference.buffers[0] = (int16_t *)k_malloc(n_samples * sizeof(microphone_sample_t));
    if (inference.buffers[0] == NULL) {
        LOG_ERR("Failed to allocate inference buffer 0");
        return false;
    }
    
    inference.buffers[1] = (int16_t *)k_malloc(n_samples * sizeof(microphone_sample_t));
    if (inference.buffers[1] == NULL) {
        LOG_ERR("Failed to allocate inference buffer 1");
        k_free(inference.buffers[0]);
        return false;
    }
    
    // Initialize inference state
    inference.buf_select = 0;
    inference.buf_ready = 0;
    inference.buf_count = 0;
    inference.n_samples = n_samples;
    
    // Start DMIC
    int ret = dmic_trigger(mic_dev, DMIC_TRIGGER_START);
    if (ret < 0) {
        LOG_ERR("Failed to start DMIC: %d", ret);
        k_free(inference.buffers[0]);
        k_free(inference.buffers[1]);
        return false;
    }
    
    is_recording = true;
    
    // Collect audio samples
    size_t samples_collected = 0;
    while (samples_collected < n_samples) {
        void *mem_ptr;
        size_t size;
        
        ret = dmic_read(mic_dev, 0, &mem_ptr, &size, 100);  // 100ms timeout
        if (ret < 0) {
            LOG_WRN("DMIC read failed: %d", ret);
            continue;
        }
        
        if (size > 0) {
            size_t samples_available = size / sizeof(int16_t);
            size_t samples_to_copy = MIN(samples_available, n_samples - samples_collected);
            
            memcpy(&inference.buffers[inference.buf_select][samples_collected], 
                   mem_ptr, samples_to_copy * sizeof(int16_t));
            
            samples_collected += samples_to_copy;
            LOG_DBG("Collected %zu samples, total: %zu/%d", 
                   samples_to_copy, samples_collected, n_samples);
        }
        
        k_sleep(K_MSEC(10));
    }
    
    inference.buf_ready = 1;
    is_recording = false;
    
    LOG_INF("Audio collection complete: %zu samples", samples_collected);
    return true;
}

/**
 * @brief      Check if microphone is recording
 */
bool ei_microphone_inference_is_recording(void) {
    return is_recording;
}

/**
 * @brief      Get inference data
 */
int ei_microphone_inference_get_data(size_t offset, size_t length, float *out_ptr) {
    if (!inference.buf_ready) {
        LOG_ERR("Inference buffer not ready");
        return -1;
    }
    
    if (offset + length > inference.n_samples) {
        LOG_ERR("Requested data exceeds buffer size");
        return -1;
    }
    
    // Convert int16 to float
    numpy::int16_to_float(&inference.buffers[inference.buf_select][offset], out_ptr, length);
    return 0;
}

/**
 * @brief      Reset inference buffers
 */
void ei_microphone_inference_reset_buffers(void) {
    inference.buf_ready = 0;
    inference.buf_count = 0;
}

/**
 * @brief      End microphone inference
 */
bool ei_microphone_inference_end(void) {
    LOG_INF("Ending microphone inference");
    
    // Stop DMIC
    int ret = dmic_trigger(mic_dev, DMIC_TRIGGER_STOP);
    if (ret < 0) {
        LOG_WRN("Failed to stop DMIC: %d", ret);
    }
    
    // Free inference buffers
    if (inference.buffers[0]) {
        k_free(inference.buffers[0]);
        inference.buffers[0] = NULL;
    }
    
    if (inference.buffers[1]) {
        k_free(inference.buffers[1]);
        inference.buffers[1] = NULL;
    }
    
    // Reset state
    inference.buf_ready = 0;
    inference.buf_count = 0;
    is_recording = false;
    
    return true;
}
