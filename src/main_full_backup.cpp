/* Simplified main for VM3011 microphone - following working project pattern */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <string.h>

// Edge Impulse SDK files
#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "model-parameters/model_metadata.h"

// Microphone driver (following working project)
#include "ei_microphone_zephyr.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

// Test data for validation
static int16_t test_audio_data[EI_CLASSIFIER_RAW_SAMPLE_COUNT];
static bool test_data_initialized = false;

// Initialize test data with a known pattern
static void init_test_data() {
    if (test_data_initialized) return;
    
    // Generate a known test pattern (sine wave at 1kHz)
    for (size_t i = 0; i < EI_CLASSIFIER_RAW_SAMPLE_COUNT; i++) {
        float t = (float)i / EI_CLASSIFIER_FREQUENCY;
        float sine_wave = 0.5f * sinf(2.0f * 3.14159f * 1000.0f * t); // 1kHz sine
        test_audio_data[i] = (int16_t)(sine_wave * 16000.0f);
    }
    test_data_initialized = true;
    LOG_INF("Test data initialized with 1kHz sine wave");
}

// Signal callback for run_classifier() - full window
static int test_signal_get_data_full(size_t offset, size_t length, float *out_ptr) {
    for (size_t i = 0; i < length; i++) {
        if (offset + i < EI_CLASSIFIER_RAW_SAMPLE_COUNT) {
            out_ptr[i] = (float)test_audio_data[offset + i] / 32768.0f;
        } else {
            out_ptr[i] = 0.0f;
        }
    }
    return EIDSP_OK;
}

// Signal callback for real microphone data
static int microphone_signal_get_data(size_t offset, size_t length, float *out_ptr) {
    return ei_microphone_inference_get_data(offset, length, out_ptr);
}

// Signal callback for run_classifier_continuous() - slice window
static int test_signal_get_data_slice(size_t offset, size_t length, float *out_ptr) {
    // For continuous classifier, we feed only a slice
    for (size_t i = 0; i < length; i++) {
        if (offset + i < EI_CLASSIFIER_SLICE_SIZE) {
            // Use the first slice of our test data
            out_ptr[i] = (float)test_audio_data[offset + i] / 32768.0f;
        } else {
            out_ptr[i] = 0.0f;
        }
    }
    return EIDSP_OK;
}

// Test regular classifier with known data
static bool test_run_classifier() {
    LOG_INF("=== Testing run_classifier() with known data ===");
    
    signal_t signal;
    signal.total_length = EI_CLASSIFIER_RAW_SAMPLE_COUNT;
    signal.get_data = &test_signal_get_data_full;
    
    ei_impulse_result_t result = {0};
    EI_IMPULSE_ERROR res = run_classifier(&signal, &result, false);
    
    if (res != EI_IMPULSE_OK) {
        LOG_ERR("run_classifier failed: %d", res);
        return false;
    }
    
    LOG_INF("run_classifier() results:");
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        LOG_INF("  %s: %.6f", result.classification[i].label, result.classification[i].value);
    }
    
    return true;
}

// Test continuous classifier with same known data
static bool test_run_classifier_continuous() {
    LOG_INF("=== Testing run_classifier_continuous() with known data ===");
    
    signal_t signal;
    signal.total_length = EI_CLASSIFIER_SLICE_SIZE;
    signal.get_data = &test_signal_get_data_slice;
    
    ei_impulse_result_t results[4]; // Store 4 slice results
    
    // Run 4 slices to fill the sliding window
    for (int slice = 0; slice < 4; slice++) {
        LOG_INF("Processing slice %d/%d...", slice + 1, 4);
        
        EI_IMPULSE_ERROR res = run_classifier_continuous(&signal, &results[slice], false);
        
        if (res != EI_IMPULSE_OK) {
            LOG_ERR("run_classifier_continuous failed on slice %d: %d", slice, res);
            return false;
        }
        
        LOG_INF("Slice %d results:", slice + 1);
        for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
            LOG_INF("  %s: %.6f", results[slice].classification[i].label, results[slice].classification[i].value);
        }
        
        // Check if results are identical across slices (bad sign)
        if (slice > 0) {
            bool identical = true;
            for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
                if (fabsf(results[slice].classification[i].value - results[slice-1].classification[i].value) > 0.001f) {
                    identical = false;
                    break;
                }
            }
            if (identical) {
                LOG_ERR("*** WARNING: Slice %d results identical to slice %d! ***", slice + 1, slice);
            }
        }
    }
    
    return true;
}

// Main test function
static bool run_classifier_tests() {
    LOG_INF("=== Starting Classifier Validation Tests ===");
    
    init_test_data();
    
    bool test1 = test_run_classifier();
    k_msleep(1000); // Brief pause between tests
    
    bool test2 = test_run_classifier_continuous();
    
    LOG_INF("=== Test Results Summary ===");
    LOG_INF("run_classifier(): %s", test1 ? "PASS" : "FAIL");
    LOG_INF("run_classifier_continuous(): %s", test2 ? "PASS" : "FAIL");  
    
    if (test1 && test2) {
        LOG_INF("=== NEXT STEP: Compare the results above ===");
        LOG_INF("If run_classifier() gives different results than run_classifier_continuous(),");
        LOG_INF("then there's likely an API usage issue or SDK bug.");
        LOG_INF("If both give identical results, the model may be broken.");
    }
    
    return test1 && test2;
}

#define SAMPLE_RATE           EI_CLASSIFIER_FREQUENCY
#define BYTES_PER_SAMPLE      sizeof(int16_t)
#define SLICE_SIZE            EI_CLASSIFIER_SLICE_SIZE        // 4000 samples = 0.25 seconds
#define TOTAL_WINDOW_SIZE     EI_CLASSIFIER_RAW_SAMPLE_COUNT  // 16000 samples = 1 second

// PDM pins and configuration (from Edge Impulse)
#define PDM_CLK_PIN    41  // P1.09 (32+9)
#define PDM_DIN_PIN    27  // P0.27 (32+6) 
#define MIC_ENABLE_PIN 25  // P0.25 - VM3011 enable

// Audio processing configuration
#define AUDIO_DSP_SAMPLE_BUFFER_SIZE 4000

// VM3011 microphone using DMIC API (like working project)
static const struct device *vm3011_dev;

// Slice buffer for continuous processing (much smaller!)
static int16_t slice_buffer[SLICE_SIZE] = {0};
static size_t slice_index = 0;
static bool slice_ready = false;

// Threading for inference processing
K_THREAD_STACK_DEFINE(inference_stack, 8192);
struct k_thread inference_thread_data;
K_SEM_DEFINE(inference_sem, 0, 1);
K_MUTEX_DEFINE(slice_mutex);
static int16_t inference_slice[SLICE_SIZE] = {0};
static bool inference_running = false;
static bool inference_slice_valid = false;  // Track if inference_slice has real data

// GPIO specifications - Fixed for Thingy53 (led0=red, led1=green, led2=blue)
static const struct gpio_dt_spec red_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led0), gpios, {0});
static const struct gpio_dt_spec green_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led1), gpios, {0});
static const struct gpio_dt_spec blue_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led2), gpios, {0});

// VM3011 microphone enable pin (CRITICAL!)
static const struct gpio_dt_spec mic_enable = {
    .port = DEVICE_DT_GET(DT_NODELABEL(gpio0)),
    .pin = 25,
    .dt_flags = GPIO_ACTIVE_HIGH
};

// LED control functions
static void set_leds(bool red, bool green, bool blue) {
    if (device_is_ready(red_led.port)) {
        gpio_pin_set_dt(&red_led, red ? 1 : 0);
    }
    if (device_is_ready(green_led.port)) {
        gpio_pin_set_dt(&green_led, green ? 1 : 0);
    }
    if (device_is_ready(blue_led.port)) {
        gpio_pin_set_dt(&blue_led, blue ? 1 : 0);
    }
}

static void indicate_startup(void) {
    LOG_INF("LED startup sequence...");
    // Flash LEDs 3 times to indicate startup
    for (int i = 0; i < 3; i++) {
        set_leds(true, true, true);
        k_msleep(200);
        set_leds(false, false, false);
        k_msleep(200);
    }
}

static void indicate_status(const char* status) {
    if (strcmp(status, "ready") == 0) {
        set_leds(false, false, true);  // Blue when ready
    } else if (strcmp(status, "processing") == 0) {
        set_leds(true, false, true);   // Red and blue during processing
    } else if (strcmp(status, "gunshot") == 0) {
        // Flash red rapidly for gunshot detection
        for (int i = 0; i < 6; i++) {
            set_leds(true, false, false);
            k_msleep(100);
            set_leds(false, false, false);
            k_msleep(100);
        }
        set_leds(false, false, true); // Return to ready
    } else if (strcmp(status, "chainsaw") == 0) {
        // Flash green rapidly for chainsaw detection
        for (int i = 0; i < 6; i++) {
            set_leds(false, true, false);
            k_msleep(100);
            set_leds(false, false, false);
            k_msleep(100);
        }
        set_leds(false, false, true); // Return to ready
    } else {
        set_leds(false, false, false); // Off for normal/idle
    }
}

// Test microphone functionality
static void test_microphone_data(int16_t *data, size_t samples) {
    static bool first_test = true;
    static int16_t min_val = INT16_MAX;
    static int16_t max_val = INT16_MIN;
    static uint32_t zero_count = 0;
    static uint32_t total_samples = 0;
    static bool microphone_failed = false;
    
    for (size_t i = 0; i < samples; i++) {
        int16_t sample = data[i];
        total_samples++;
        
        if (sample == 0) zero_count++;
        if (sample < min_val) min_val = sample;
        if (sample > max_val) max_val = sample;
    }
    
    // Report every 1000 samples
    if (total_samples >= 1000 && first_test) {
        LOG_WRN("MIC TEST: %u samples, min=%d, max=%d, zeros=%u%%", 
                total_samples, min_val, max_val, (zero_count * 100) / total_samples);
        
        if (min_val == max_val) {
            LOG_ERR("*** MICROPHONE FAILURE: All samples identical! Switching to test mode ***");
            microphone_failed = true;
        } else if ((max_val - min_val) < 100) {
            LOG_WRN("*** LOW AUDIO VARIATION: Range only %d. Switching to test mode ***", max_val - min_val);
            microphone_failed = true;
        } else {
            LOG_INF("*** MICROPHONE OK: Good variation detected ***");
        }
        first_test = false;
    }
    
    // Generate test audio if microphone failed
    if (microphone_failed && total_samples > 1000) {
        static uint32_t test_counter = 0;
        test_counter++;
        
        for (size_t i = 0; i < samples; i++) {
            // Generate HIGHLY varying sine wave pattern that changes over time
            float t = (float)(total_samples + i) / SAMPLE_RATE;
            float time_factor = (float)test_counter / 100.0f;  // Changes over multiple calls
            
            // Multiple varying frequencies and amplitudes
            float freq1 = 500.0f + 300.0f * sin(t * 0.7f + time_factor);
            float freq2 = 1200.0f + 500.0f * cos(t * 1.3f + time_factor * 2.0f);
            float amplitude = 0.4f + 0.3f * sin(t * 0.2f + time_factor * 0.5f);
            
            float sine_wave = amplitude * (0.6f * sin(2.0f * 3.14159f * freq1 * t) + 
                                          0.4f * sin(2.0f * 3.14159f * freq2 * t));
            
            // Add significant varying noise that changes over time
            uint32_t rand_val = k_uptime_get_32() + i + test_counter * 1000;
            float noise = ((float)(rand_val % 2000) / 1000.0f - 1.0f) * 0.2f;
            
            // Add DC offset that varies to simulate different audio patterns
            float dc_offset = 0.1f * sin(time_factor * 0.1f);
            
            data[i] = (int16_t)((sine_wave + noise + dc_offset) * 12000.0f);
        }
        
        // Log to verify data is changing
        if (test_counter % 50 == 0) {
            LOG_INF("TEST MODE: Generated varying audio (iteration %u, first=%d, last=%d)", 
                    test_counter, data[0], data[samples-1]);
        }
    }
}

// Test microphone slice data quality
static void test_slice_data(int16_t *data, size_t samples) {
    static bool first_test = true;
    static int16_t min_val = INT16_MAX;
    static int16_t max_val = INT16_MIN;
    static uint32_t zero_count = 0;
    static uint32_t total_samples = 0;
    
    for (size_t i = 0; i < samples; i++) {
        int16_t sample = data[i];
        total_samples++;
        
        if (sample == 0) zero_count++;
        if (sample < min_val) min_val = sample;
        if (sample > max_val) max_val = sample;
    }
    
    // Report every slice for first few, then every 100 slices
    if (first_test || total_samples % (SLICE_SIZE * 100) == 0) {
        LOG_INF("SLICE TEST: %u total samples, min=%d, max=%d, zeros=%u%%, range=%d", 
                total_samples, min_val, max_val, (zero_count * 100) / total_samples, max_val - min_val);
        
        if (min_val == max_val) {
            LOG_ERR("*** SLICE FAILURE: All samples identical! ***");
        } else if ((max_val - min_val) < 100) {
            LOG_WRN("*** LOW SLICE VARIATION: Range only %d ***", max_val - min_val);
        } else {
            LOG_INF("*** SLICE DATA OK: Good variation detected ***");
        }
        first_test = false;
    }
}

// Edge Impulse signal callback for continuous processing
static int microphone_slice_signal_get_data(size_t offset, size_t length, float *out_ptr) {
    static uint32_t call_count = 0;
    static float last_sum = 0.0f;
    static uint32_t last_hash = 0;
    call_count++;
    
    // CRITICAL: Check if we have valid audio data before processing
    if (!inference_slice_valid) {
        LOG_ERR("*** CRITICAL: Signal callback called before valid audio data! ***");
        // Fill with zeros to prevent garbage
        for (size_t i = 0; i < length; i++) {
            out_ptr[i] = 0.0f;
        }
        return EIDSP_OK;
    }
    
    // Convert to float and calculate statistics AND hash
    float sum = 0.0f;
    uint32_t data_hash = 0;
    for (size_t i = 0; i < length; i++) {
        if (offset + i < SLICE_SIZE) {
            int16_t raw_sample = inference_slice[offset + i];
            float sample = (float)raw_sample / 32768.0f;
            out_ptr[i] = sample;
            sum += fabs(sample);
            
            // Simple hash to detect if buffer content is changing
            data_hash = data_hash * 31 + (uint32_t)(raw_sample + 32768);
        } else {
            out_ptr[i] = 0.0f; // Padding if needed
        }
    }
    
    // Log statistics on first call of each slice (when offset == 0)
    if (offset == 0 && length > 0) {
        int16_t first_sample = inference_slice[0];
        
        // Log audio statistics for debugging
        int32_t min_val = 32767, max_val = -32768, sum_int = 0;
        for (size_t i = 0; i < 100; i++) { // Check first 100 samples
            int16_t sample = inference_slice[i];
            if (sample < min_val) min_val = sample;
            if (sample > max_val) max_val = sample;
            sum_int += abs(sample);
        }
        int32_t avg_abs = sum_int / 100;
        
        // Check if data is changing between calls
        float sum_change = fabs(sum - last_sum);
        if (call_count > 1 && sum_change < 0.001f) {
            LOG_ERR("*** CALLBACK DATA FROZEN: Sum barely changed (%.6f -> %.6f, diff=%.6f) ***", 
                    last_sum, sum, sum_change);
        }
        
        // Check if buffer content hash changed
        if (call_count > 1 && data_hash == last_hash) {
            LOG_ERR("*** CALLBACK BUFFER IDENTICAL: Hash unchanged (%u) - Buffer copy failed! ***", data_hash);
        }
        
        // Additional validation: Check if first sample is always the same
        static int16_t last_first_sample = 0;
        if (call_count > 1 && first_sample == last_first_sample) {
            LOG_WRN("*** CALLBACK SAME FIRST SAMPLE: %d - Possible buffer reuse ***", first_sample);
        }
        last_first_sample = first_sample;
        
        LOG_INF("Audio callback (call %u): first=%d, min=%d, max=%d, avg_abs=%d, sum=%.3f, hash=%u", 
                call_count, first_sample, min_val, max_val, avg_abs, sum, data_hash);
        
        last_sum = sum;
        last_hash = data_hash;
    }
    
    return EIDSP_OK;
}

// Process classification results and provide feedback
static void handle_classification_result(ei_impulse_result_t *result) {
    static size_t inference_count = 0;
    static float last_gunshot = -1.0f;
    static float last_chainsaw = -1.0f;
    static float last_background = -1.0f;
    
    inference_count++;
    
    // Find highest confidence classification
    float max_confidence = 0.0f;
    const char* detected_label = "background";
    
    for (size_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ix++) {
        if (result->classification[ix].value > max_confidence) {
            max_confidence = result->classification[ix].value;
            detected_label = result->classification[ix].label;
        }
    }
    
    // Check for identical results (major red flag!)
    float current_gunshot = -1.0f, current_chainsaw = -1.0f, current_background = -1.0f;
    for (size_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ix++) {
        if (strcmp(result->classification[ix].label, "gunshot") == 0) {
            current_gunshot = result->classification[ix].value;
        } else if (strcmp(result->classification[ix].label, "chainsaw") == 0) {
            current_chainsaw = result->classification[ix].value;
        } else if (strcmp(result->classification[ix].label, "background") == 0) {
            current_background = result->classification[ix].value;
        }
    }
    
    // Flag identical results
    if (inference_count > 5 && 
        fabs(current_gunshot - last_gunshot) < 0.001f &&
        fabs(current_chainsaw - last_chainsaw) < 0.001f &&
        fabs(current_background - last_background) < 0.001f) {
        LOG_ERR("*** IDENTICAL RESULTS DETECTED (inference #%u) - CLASSIFIER STATE ISSUE! ***", inference_count);
    }
    
    last_gunshot = current_gunshot;
    last_chainsaw = current_chainsaw;
    last_background = current_background;
    
    // Log results every 4th inference (once per second)
    if (inference_count % 4 == 0) {
        LOG_INF("=== 1-second results (inference #%d) ===", inference_count);
        for (size_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ix++) {
            LOG_INF("  %s: %.3f", result->classification[ix].label, result->classification[ix].value);
        }
        LOG_INF("Highest: %s (%.3f)", detected_label, max_confidence);
    }
    
    // Immediate response for high-confidence detections
    if (max_confidence > 0.6f) {
        LOG_WRN("*** DETECTED: %s (confidence: %.3f) ***", detected_label, max_confidence);
        
        if (strcmp(detected_label, "gunshot") == 0) {
            indicate_status("gunshot");
        } else if (strcmp(detected_label, "chainsaw") == 0) {
            indicate_status("chainsaw");
        }
    } else {
        // Only update status on full second boundaries to avoid LED flicker
        if (inference_count % 4 == 0) {
            indicate_status("ready");
        }
    }
}

// Inference thread - runs classification without blocking audio
void inference_thread_entry(void *p1, void *p2, void *p3) {
    while (1) {
        // Wait for signal to process a slice
        k_sem_take(&inference_sem, K_FOREVER);
        
        inference_running = true;
        LOG_INF("Inference thread: Processing slice...");
        
        // DEBUG: Check inference buffer content before processing
        int32_t sum_debug = 0, min_debug = 32767, max_debug = -32768;
        uint32_t zero_count_debug = 0;
        for (size_t i = 0; i < 100; i++) {
            int16_t sample = inference_slice[i];
            sum_debug += abs(sample);
            if (sample == 0) zero_count_debug++;
            if (sample < min_debug) min_debug = sample;
            if (sample > max_debug) max_debug = sample;
        }
        LOG_INF("DEBUG: About to process - sum_abs_100=%d, min=%d, max=%d, zeros=%u%%, first=%d, last=%d", 
                sum_debug, min_debug, max_debug, (zero_count_debug * 100) / 100, 
                inference_slice[0], inference_slice[SLICE_SIZE-1]);
        
        // CRITICAL: Validate we have real varying data
        if (min_debug == max_debug) {
            LOG_ERR("*** SKIPPING INFERENCE: All samples identical (%d) - bad audio data! ***", min_debug);
            inference_running = false;
            continue;
        }
        
        if (zero_count_debug > 90) { // More than 90% zeros
            LOG_ERR("*** SKIPPING INFERENCE: Too many zeros (%u%%) - likely bad audio data! ***", (zero_count_debug * 100) / 100);
            inference_running = false;
            continue;
        }
        
        if ((max_debug - min_debug) < 10) {
            LOG_WRN("*** LOW INFERENCE VARIATION: Range only %d. Results may be identical ***", max_debug - min_debug);
        }
        
        // Set up signal for this slice (IMPORTANT: Use EI_CLASSIFIER_SLICE_SIZE!)
        signal_t signal;
        signal.total_length = EI_CLASSIFIER_SLICE_SIZE;  // Use Edge Impulse's slice size!
        signal.get_data = &microphone_slice_signal_get_data;
        
        // CRITICAL FIX: Reset inference state every few inferences to prevent corruption
        static uint32_t inference_count = 0;
        inference_count++;
        
        if (inference_count % 10 == 1) {  // Reset every 10 inferences
            LOG_INF("Resetting inference engine state (inference #%u)", inference_count);
            run_classifier_deinit();
            k_msleep(10);  // Brief pause
            run_classifier_init();
        }
        
        // Run continuous classifier on this slice (designed for real-time!)
        ei_impulse_result_t result = {0};
        uint32_t start_time = k_uptime_get_32();
        
        EI_IMPULSE_ERROR res = run_classifier_continuous(&signal, &result, false);
        uint32_t process_time = k_uptime_get_32() - start_time;
        
        if (res == EI_IMPULSE_OK) {
            LOG_INF("Inference completed in %u ms", process_time);
            handle_classification_result(&result);
        } else {
            LOG_ERR("Continuous classifier error: %d", res);
        }
        
        inference_running = false;
    }
}

int main(void) {
    int ret;
    void *block;
    size_t size;

    LOG_INF("=== Acoustic Guardian v2.0 Starting ===");
    LOG_INF("Slice size: %d samples (%.1f ms)", SLICE_SIZE, (float)SLICE_SIZE * 1000.0f / SAMPLE_RATE);
    LOG_INF("Sample rate: %d Hz", SAMPLE_RATE);
    LOG_INF("PDM buffer size: %d samples", AUDIO_DSP_SAMPLE_BUFFER_SIZE);
    
    // Initialize LEDs first
    LOG_INF("Initializing LEDs...");
    if (!device_is_ready(red_led.port) || !device_is_ready(green_led.port) || !device_is_ready(blue_led.port)) {
        LOG_ERR("LED GPIO not ready");
        return -1;
    }
    gpio_pin_configure_dt(&red_led, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&green_led, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&blue_led, GPIO_OUTPUT_INACTIVE);
    LOG_INF("LEDs initialized successfully");
    
    // CRITICAL: Enable VM3011 microphone power
    LOG_INF("Enabling VM3011 microphone...");
    if (!device_is_ready(mic_enable.port)) {
        LOG_ERR("Microphone enable GPIO not ready");
        return -1;
    }
    gpio_pin_configure_dt(&mic_enable, GPIO_OUTPUT_ACTIVE);
    gpio_pin_set_dt(&mic_enable, 1);  // Power on the microphone
    LOG_INF("VM3011 microphone enabled on P0.25");
    
    // Give microphone time to power up
    k_msleep(100);
    
    indicate_startup();

    // Initialize VM3011 microphone (working project approach)
    LOG_INF("Initializing VM3011 microphone...");
    
    if (!ei_microphone_init()) {
        LOG_ERR("VM3011 microphone init failed");
        return -1;
    }
    
    LOG_INF("VM3011 microphone initialized successfully");

    // Initialize Edge Impulse continuous classifier BEFORE starting PDM
    LOG_INF("Initializing Edge Impulse continuous classifier...");
    run_classifier_init();
    LOG_INF("Edge Impulse continuous classifier initialized");

    // Run validation tests to determine if model or implementation is broken
    LOG_INF("Running classifier validation tests...");
    run_classifier_tests();
    LOG_INF("Validation tests completed - check results above");
    k_msleep(2000); // Give time to read results

    // Start HIGH PRIORITY inference thread for run_classifier_continuous
    k_thread_create(&inference_thread_data, inference_stack,
                    K_THREAD_STACK_SIZEOF(inference_stack),
                    inference_thread_entry,
                    NULL, NULL, NULL,
                    K_PRIO_PREEMPT(10), 0, K_NO_WAIT);  // HIGH PRIORITY - preempts audio
    k_thread_name_set(&inference_thread_data, "inference_hp");
    LOG_INF("HIGH PRIORITY inference thread started (prio 10) for run_classifier_continuous");

    // Start microphone inference for continuous slice processing
    if (!ei_microphone_inference_start(SLICE_SIZE, 250)) { // 250ms = 4000 samples at 16kHz
        LOG_ERR("Failed to start microphone inference");
        return -1;
    }
    LOG_INF("Microphone inference started for slice-based processing");
    
    LOG_INF("=== System Ready - Processing %d-sample slices ===", SLICE_SIZE);
    indicate_status("ready");

    // Let PDM stabilize before reading
    k_msleep(100);
    LOG_INF("Starting LOW PRIORITY audio capture loop (main thread)...");
    LOG_INF("=== DUAL-TASK ARCHITECTURE ===");
    LOG_INF("  - Main thread (LOW PRIORITY): Continuous audio capture from VM3011");  
    LOG_INF("  - Inference thread (HIGH PRIORITY): run_classifier_continuous processing");
    LOG_INF("  - Communication: Non-blocking semaphore + mutex");

    size_t loop_count = 0;
    size_t successful_reads = 0;

    // Main continuous processing loop - LOW PRIORITY AUDIO CAPTURE
    while (1) {
        loop_count++;
        
        // Wait for microphone slice to be ready (non-blocking audio capture)
        while (ei_microphone_inference_is_recording()) {
            k_msleep(1); // Small yield while audio is being captured
        }
        
        // Get the captured slice directly from microphone driver
        successful_reads++;
        
        // Log first few successful reads for debugging
        if (successful_reads <= 5) {
            LOG_INF("Read %d: Got microphone slice with %d samples", successful_reads, SLICE_SIZE);
        }
        
        // Copy slice data from microphone driver to our slice buffer
        float temp_float_buffer[SLICE_SIZE];
        if (ei_microphone_inference_get_data(0, SLICE_SIZE, temp_float_buffer) == 0) {
            // Convert float back to int16_t for processing
            for (size_t i = 0; i < SLICE_SIZE; i++) {
                slice_buffer[slice_index] = (int16_t)(temp_float_buffer[i] * 32768.0f);
                slice_index++;
                
                if (slice_index >= SLICE_SIZE) {
                    slice_ready = true;
                    slice_index = 0; // Reset for next slice
                    LOG_INF("Slice ready with %d samples (read #%zu)", SLICE_SIZE, successful_reads);
                    break;
                }
            }
        } else {
            // Microphone read failed - generate test data
            static bool test_mode_announced = false;
            if (!test_mode_announced) {
                LOG_WRN("=== SWITCHING TO TEST AUDIO MODE ===");
                LOG_INF("Microphone read failed - generating synthetic audio for testing");
                test_mode_announced = true;
            }
            
            // Generate test audio chunk
            for (size_t i = 0; i < SLICE_SIZE; i++) {
                // Generate varying sine wave + noise
                float t = (float)(successful_reads * SLICE_SIZE + i) / SAMPLE_RATE;
                float freq = 800.0f + 400.0f * sinf(t * 0.5f);  // Varying frequency 400-1200 Hz
                float amplitude = 0.3f + 0.2f * sinf(t * 0.3f); // Varying amplitude
                float sine_wave = amplitude * sinf(2.0f * 3.14159f * freq * t);
                
                // Add controlled noise
                uint32_t rand_val = k_uptime_get_32() + i + successful_reads;
                float noise = ((float)(rand_val % 1000) / 1000.0f - 0.5f) * 0.1f;
                
                slice_buffer[slice_index] = (int16_t)((sine_wave + noise) * 16000.0f);
                slice_index++;
                
                if (slice_index >= SLICE_SIZE) {
                    slice_ready = true;
                    slice_index = 0;
                    break;
                }
            }
        }
        
        // Reset microphone for next slice
        ei_microphone_inference_reset_buffers();

        // Process slice when ready - TRIGGER HIGH PRIORITY INFERENCE
        if (slice_ready && !inference_running) {
            LOG_INF("Slice ready - copying to HIGH PRIORITY inference thread...");
            
            // Test slice data quality
            test_slice_data(slice_buffer, SLICE_SIZE);
            
            // Quick copy to inference buffer (very fast, non-blocking)
            k_mutex_lock(&slice_mutex, K_FOREVER);
            memcpy(inference_slice, slice_buffer, SLICE_SIZE * sizeof(int16_t));
            inference_slice_valid = true;  // Mark that we now have real data
            k_mutex_unlock(&slice_mutex);
            
            // Signal HIGH PRIORITY inference thread to process (non-blocking)
            k_sem_give(&inference_sem);
            
            // IMPORTANT: Reset for next slice (don't clear data until copy is done)
            slice_ready = false;
        }
        
        // Small yield to prevent busy waiting
        k_yield();
    }

    return 0;
}