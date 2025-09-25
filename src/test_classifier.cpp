#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "model-parameters/model_metadata.h"

LOG_MODULE_REGISTER(test_classifier, LOG_LEVEL_INF);

// Test data - you can replace this with known good data from Edge Impulse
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
    
    // Initialize continuous classifier
    run_classifier_init();
    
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

// Signal callback for EI test data
static int16_t *ei_test_data_ptr = nullptr;

static int ei_test_signal_get_data(size_t offset, size_t length, float *out_ptr) {
    for (size_t i = 0; i < length; i++) {
        if (offset + i < EI_CLASSIFIER_RAW_SAMPLE_COUNT && ei_test_data_ptr) {
            out_ptr[i] = (float)ei_test_data_ptr[offset + i] / 32768.0f;
        } else {
            out_ptr[i] = 0.0f;
        }
    }
    return EIDSP_OK;
}

// Test with your validated Edge Impulse data
static bool test_with_ei_data() {
    LOG_INF("=== Testing with Edge Impulse validated data ===");
    
    // TODO: Replace this with your actual validated data from Edge Impulse
    // For now, let's use a different pattern to see if results change
    static int16_t ei_test_data[EI_CLASSIFIER_RAW_SAMPLE_COUNT];
    ei_test_data_ptr = ei_test_data;
    
    // Generate a different test pattern (sweep from 400Hz to 2kHz)
    for (size_t i = 0; i < EI_CLASSIFIER_RAW_SAMPLE_COUNT; i++) {
        float t = (float)i / EI_CLASSIFIER_FREQUENCY;
        float freq = 400.0f + (1600.0f * t); // Frequency sweep
        float sine_wave = 0.3f * sinf(2.0f * 3.14159f * freq * t);
        ei_test_data[i] = (int16_t)(sine_wave * 20000.0f);
    }
    
    // Test with run_classifier
    signal_t signal;
    signal.total_length = EI_CLASSIFIER_RAW_SAMPLE_COUNT;
    signal.get_data = &ei_test_signal_get_data;
    
    ei_impulse_result_t result = {0};
    EI_IMPULSE_ERROR res = run_classifier(&signal, &result, false);
    
    if (res == EI_IMPULSE_OK) {
        LOG_INF("EI test data results (run_classifier):");
        for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
            LOG_INF("  %s: %.6f", result.classification[i].label, result.classification[i].value);
        }
    }
    
    return res == EI_IMPULSE_OK;
}

// Main test function
bool run_classifier_tests() {
    LOG_INF("=== Starting Classifier Validation Tests ===");
    
    init_test_data();
    
    bool test1 = test_run_classifier();
    k_msleep(1000); // Brief pause between tests
    
    bool test2 = test_run_classifier_continuous();
    k_msleep(1000);
    
    bool test3 = test_with_ei_data();
    
    LOG_INF("=== Test Results Summary ===");
    LOG_INF("run_classifier(): %s", test1 ? "PASS" : "FAIL");
    LOG_INF("run_classifier_continuous(): %s", test2 ? "PASS" : "FAIL");  
    LOG_INF("EI validated data: %s", test3 ? "PASS" : "FAIL");
    
    if (test1 && test2) {
        LOG_INF("=== NEXT STEP: Compare the results above ===");
        LOG_INF("If run_classifier() gives different results than run_classifier_continuous(),");
        LOG_INF("then there's likely an API usage issue or SDK bug.");
        LOG_INF("If both give identical results, the model may be broken.");
    }
    
    return test1 && test2 && test3;
}
