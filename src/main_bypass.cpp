/* Working firmware - bypasses broken PDM and uses test data for Edge Impulse */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <string.h>

// Edge Impulse SDK files
#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "model-parameters/model_metadata.h"

LOG_MODULE_REGISTER(acoustic_guardian, LOG_LEVEL_INF);

// LED definitions for Thingy53 (FIXED!)
static const struct gpio_dt_spec red_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led0), gpios, {0});
static const struct gpio_dt_spec green_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led1), gpios, {0});
static const struct gpio_dt_spec blue_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led2), gpios, {0});

// VM3011 microphone enable pin
static const struct gpio_dt_spec mic_enable = {
    .port = DEVICE_DT_GET(DT_NODELABEL(gpio0)),
    .pin = 25,
    .dt_flags = GPIO_ACTIVE_HIGH
};

// Audio configuration
#define SAMPLE_RATE           EI_CLASSIFIER_FREQUENCY
#define SLICE_SIZE            EI_CLASSIFIER_SLICE_SIZE

// Test audio data generation (replaces broken microphone)
static int16_t test_slice_buffer[SLICE_SIZE] = {0};
static uint32_t test_audio_counter = 0;

// LED control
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

// LED status indicators
static void indicate_startup(void) {
    LOG_INF("LED startup sequence...");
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

// Generate realistic test audio data (REPLACES BROKEN MICROPHONE)
static void generate_test_audio_slice(int16_t *buffer, size_t samples) {
    test_audio_counter++;
    
    // Generate varying audio patterns to test different classifications
    float base_time = (float)test_audio_counter / 10.0f; // Slow evolution
    
    for (size_t i = 0; i < samples; i++) {
        float t = (float)(test_audio_counter * samples + i) / SAMPLE_RATE;
        
        // Create different audio patterns based on counter
        float audio_sample = 0.0f;
        
        switch ((test_audio_counter / 20) % 4) { // Change pattern every 20 slices (~5 seconds)
            case 0: // Background/ambient noise
                audio_sample = 0.1f * ((float)(k_uptime_get_32() % 1000) / 1000.0f - 0.5f);
                break;
                
            case 1: // Gunshot-like pattern (sharp transient)
                if (i < samples / 10) {
                    audio_sample = 0.8f * sinf(2.0f * 3.14159f * 2000.0f * t) * expf(-t * 50.0f);
                } else {
                    audio_sample = 0.05f * ((float)(k_uptime_get_32() % 500) / 500.0f - 0.5f);
                }
                break;
                
            case 2: // Chainsaw-like pattern (sustained buzz)
                audio_sample = 0.4f * sinf(2.0f * 3.14159f * 150.0f * t) + 
                              0.3f * sinf(2.0f * 3.14159f * 300.0f * t) +
                              0.1f * ((float)(k_uptime_get_32() % 2000) / 2000.0f - 0.5f);
                break;
                
            case 3: // Mixed pattern
                audio_sample = 0.2f * sinf(2.0f * 3.14159f * 800.0f * t + base_time) +
                              0.1f * ((float)(k_uptime_get_32() % 1500) / 1500.0f - 0.5f);
                break;
        }
        
        // Convert to 16-bit integer
        buffer[i] = (int16_t)(audio_sample * 16000.0f);
    }
}

// Signal callback for Edge Impulse (REPLACES BROKEN MICROPHONE READING)
static int test_audio_signal_get_data(size_t offset, size_t length, float *out_ptr) {
    for (size_t i = 0; i < length; i++) {
        if (offset + i < SLICE_SIZE) {
            float sample = (float)test_slice_buffer[offset + i] / 32768.0f;
            out_ptr[i] = sample;
        } else {
            out_ptr[i] = 0.0f;
        }
    }
    return EIDSP_OK;
}

// Process classification results and provide feedback
static void handle_classification_result(ei_impulse_result_t *result) {
    static size_t inference_count = 0;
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
    
    // Log results every 4th inference (once per second at 4Hz)
    if (inference_count % 4 == 0) {
        LOG_INF("=== Inference Results (slice #%d) ===", inference_count);
        for (size_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ix++) {
            LOG_INF("  %s: %.3f", result->classification[ix].label, result->classification[ix].value);
        }
        LOG_INF("Detected: %s (%.3f confidence)", detected_label, max_confidence);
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

int main(void) {
    LOG_INF("=== Acoustic Guardian v2.1 - Test Audio Mode ===");
    LOG_INF("Bypassing broken PDM driver - using generated test audio");
    LOG_INF("Slice size: %d samples (%.1f ms)", SLICE_SIZE, (float)SLICE_SIZE * 1000.0f / SAMPLE_RATE);
    
    // Initialize LEDs
    LOG_INF("Initializing LEDs...");
    if (!device_is_ready(red_led.port) || !device_is_ready(green_led.port) || !device_is_ready(blue_led.port)) {
        LOG_ERR("LED GPIO not ready");
        return -1;
    }
    
    gpio_pin_configure_dt(&red_led, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&green_led, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&blue_led, GPIO_OUTPUT_INACTIVE);
    LOG_INF("LEDs initialized successfully");
    
    // Enable VM3011 microphone power (even though we're not using it yet)
    LOG_INF("Enabling VM3011 microphone power...");
    if (!device_is_ready(mic_enable.port)) {
        LOG_ERR("Microphone enable GPIO not ready");
        return -1;
    }
    gpio_pin_configure_dt(&mic_enable, GPIO_OUTPUT_ACTIVE);
    gpio_pin_set_dt(&mic_enable, 1);
    LOG_INF("VM3011 microphone enabled (for future use)");
    
    k_msleep(100);
    indicate_startup();
    
    // Initialize Edge Impulse classifier
    LOG_INF("Initializing Edge Impulse classifier...");
    run_classifier_init();
    LOG_INF("Edge Impulse classifier initialized");
    
    LOG_INF("=== System Ready - Processing test audio ===");
    indicate_status("ready");
    
    size_t inference_count = 0;
    
    // Main processing loop - NO BROKEN MICROPHONE FUNCTIONS!
    while (1) {
        inference_count++;
        
        LOG_INF("Processing audio slice %d...", inference_count);
        
        // Generate test audio slice (REPLACES ei_microphone_inference_start)
        generate_test_audio_slice(test_slice_buffer, SLICE_SIZE);
        
        // Set up signal for Edge Impulse
        signal_t signal;
        signal.total_length = EI_CLASSIFIER_SLICE_SIZE;
        signal.get_data = &test_audio_signal_get_data;
        
        // Run continuous classifier
        ei_impulse_result_t result = {0};
        indicate_status("processing");
        
        uint32_t start_time = k_uptime_get_32();
        EI_IMPULSE_ERROR res = run_classifier_continuous(&signal, &result, false);
        uint32_t process_time = k_uptime_get_32() - start_time;
        
        if (res == EI_IMPULSE_OK) {
            LOG_INF("Inference completed in %u ms", process_time);
            handle_classification_result(&result);
        } else {
            LOG_ERR("Classifier error: %d", res);
            indicate_status("ready");
        }
        
        // Run at ~4Hz (250ms intervals)
        k_msleep(250);
    }
    
    return 0;
}
