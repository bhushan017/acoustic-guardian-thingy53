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
static int16_t pdm_buffer_temp[2][AUDIO_DSP_SAMPLE_BUFFER_SIZE] = {0};

// PDM instance for v2.9.2
static nrfx_pdm_t pdm_instance = NRFX_PDM_INSTANCE(0);
static bool pdm_interrupt_connected = false;

// DMIC configuration structures
struct pcm_stream_cfg mic_streams = {
    .pcm_rate = AUDIO_SAMPLING_FREQUENCY,
};

struct dmic_cfg dmic_cfg = {
    .streams = &mic_streams,
};

// Global variables for PDM callback state (so we can reset between captures)
static uint8_t pdm_buf_toggle = 0;
static uint32_t pdm_callback_count = 0;

/**
 * @brief Reset callback state for new capture session
 */
static void reset_pdm_callback_state(void) {
    pdm_buf_toggle = 0;
    pdm_callback_count = 0;
}

/**
 * @brief PDM event handler for audio data collection (v2.4.0 working approach)
 */
static void inference_samples_callback(nrfx_pdm_evt_t const * p_evt)
{
    nrfx_err_t err = NRFX_SUCCESS;
    
    pdm_callback_count++;

    if(p_evt->error != 0){
        LOG_ERR("PDM handler error occurred: %d", p_evt->error);
        printk("CALLBACK: ERROR - PDM error: %d\n", p_evt->error);
        return;
    }
    
    if(true == p_evt->buffer_requested){
        pdm_buf_toggle ^= 1;
        err = nrfx_pdm_buffer_set(&pdm_instance, pdm_buffer_temp[pdm_buf_toggle], AUDIO_DSP_SAMPLE_BUFFER_SIZE);
    }
    
    if(p_evt->buffer_released != NULL){
        int16_t *samples = (int16_t *)p_evt->buffer_released;
        uint32_t n_samples_in_buffer = AUDIO_DSP_SAMPLE_BUFFER_SIZE;

        for(uint32_t i = 0; i < n_samples_in_buffer && inference.buf_count < inference.n_samples; i++) {
            inference.buffers[inference.buf_select][inference.buf_count++] = samples[i];

            if(inference.buf_count >= inference.n_samples) {
                inference.buf_select ^= 1;
                inference.buf_count = 0;
                inference.buf_ready = 1;
                break;
            }
        }
    }
}

/**
 * @brief Setup nRFx PDM for inference (v2.4.0 working approach adapted for v2.9.2)
 */
static bool setup_nrf_pdm_for_inference(void)
{
    nrfx_err_t err;

    /* PDM driver configuration */
    nrfx_pdm_config_t config_pdm = NRFX_PDM_DEFAULT_CONFIG(PDM_CLK_PIN, PDM_DIN_PIN);
    config_pdm.clock_freq = NRF_PDM_FREQ_1280K;
    config_pdm.ratio = NRF_PDM_RATIO_80X;
    config_pdm.edge = NRF_PDM_EDGE_LEFTRISING;
    config_pdm.gain_l = NRF_PDM_GAIN_MAXIMUM;
    config_pdm.gain_r = NRF_PDM_GAIN_MAXIMUM;

    // CRITICAL: Connect and enable PDM interrupt (only once per system boot!)
    // NOTE: In Zephyr 2.9.2, nRFx handles IRQ registration automatically through NRFX_IRQN_GET
    // if (!pdm_interrupt_connected) {
    //     IRQ_DIRECT_CONNECT(PDM0_IRQn, 6, nrfx_pdm_0_irq_handler, 0);
    //     irq_enable(PDM0_IRQn);
    //     pdm_interrupt_connected = true;
    // }

    err = nrfx_pdm_init(&pdm_instance, &config_pdm, inference_samples_callback);
    
    if(err != NRFX_SUCCESS){
        if (err == 195887116) { // NRFX_ERROR_ALREADY_INITIALIZED
            LOG_WRN("PDM already initialized - attempting to uninit first");
            nrfx_pdm_uninit(&pdm_instance);
            k_sleep(K_MSEC(10));
            
            err = nrfx_pdm_init(&pdm_instance, &config_pdm, inference_samples_callback);
            if(err != NRFX_SUCCESS) {
                LOG_ERR("PDM init retry failed: %d", err);
                return false;
            }
        } else {
            LOG_ERR("Failed to init PDM: %d", err);
            return false;
        }
    }
    
    // PDM initialization successful (either direct or retry)
    LOG_DBG("PDM init ok for inference");
    
    // Set initial PDM buffer (critical for v2.9.2!)
    err = nrfx_pdm_buffer_set(&pdm_instance, pdm_buffer_temp[0], AUDIO_DSP_SAMPLE_BUFFER_SIZE);
    
    if(err != NRFX_SUCCESS){
        LOG_ERR("Failed to set PDM buffer: %d", err);
        return false;
    }
    
    return true;
}

/**
 * @brief Initialize microphone using nRFx PDM API directly
 */
bool ei_microphone_init(void) {
    LOG_INF("Initializing Edge Impulse microphone with VM3011 via nRFx PDM");
    
    // Setup PDM for VM3011 - using direct nRFx API, not Zephyr drivers
    return setup_nrf_pdm_for_inference();
}

/**
 * @brief Start microphone inference (v2.4.0 working approach adapted for v2.9.2)
 */
bool ei_microphone_inference_start(uint32_t n_samples, float interval_ms) {
    LOG_INF("Starting microphone inference: %d samples", n_samples);
    
    reset_pdm_callback_state();
    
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
    
    inference.buf_select = 0;
    inference.buf_ready = 0;
    inference.buf_count = 0;
    inference.n_samples = n_samples;
    is_recording = true;
    
    if (!setup_nrf_pdm_for_inference()) {
        LOG_ERR("Failed to setup PDM for inference");
        k_free(inference.buffers[0]);
        k_free(inference.buffers[1]);
        return false;
    }
    
    nrfx_err_t err = nrfx_pdm_start(&pdm_instance);
    if (err != NRFX_SUCCESS) {
        LOG_ERR("Failed to start PDM: %d", err);
        k_free(inference.buffers[0]);
        k_free(inference.buffers[1]);
        return false;
    }
    
    LOG_INF("Audio inference started successfully");
    return true;
}

/**
 * @brief Check if microphone is recording
 */
bool ei_microphone_inference_is_recording(void) {
    return inference.buf_ready == 0;
}

/**
 * @brief Get inference data with proper int16 to float conversion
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
    
    // Use proper Edge Impulse int16 to float conversion
    ei::numpy::int16_to_float(&inference.buffers[inference.buf_select ^ 1][offset], out_ptr, length);
    
    return 0;
}

/**
 * @brief Reset inference buffers
 */
void ei_microphone_inference_reset_buffers(void) {
    inference.buf_ready = 0;
    inference.buf_count = 0;
}

/**
 * @brief End microphone inference
 */
bool ei_microphone_inference_end(void) {
    LOG_INF("Ending microphone inference");
    
    is_recording = false;
    
    nrfx_err_t err = nrfx_pdm_stop(&pdm_instance);
    if (err != NRFX_SUCCESS) {
        LOG_WRN("Failed to stop PDM: %d", err);
    }
    
    nrfx_pdm_uninit(&pdm_instance);
    
    // Free inference buffers
    if (inference.buffers[0] != NULL) {
        k_free(inference.buffers[0]);
        inference.buffers[0] = NULL;
    }
    
    if (inference.buffers[1] != NULL) {
        k_free(inference.buffers[1]);  
        inference.buffers[1] = NULL;
    }
    
    inference.buf_ready = 0;
    inference.buf_count = 0;
    
    LOG_INF("Microphone inference ended successfully");
    return true;
}