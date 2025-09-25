/* Acoustic Guardian - Forest Protection System with Real-Time Threat Detection */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

// Edge Impulse SDK files and microphone interface
#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "model-parameters/model_metadata.h"
#include "ei_microphone_zephyr.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

// LED nodes (corrected for Thingy53)
#define LED0_NODE DT_ALIAS(led0)
#define LED1_NODE DT_ALIAS(led1) 
#define LED2_NODE DT_ALIAS(led2)

static const struct gpio_dt_spec led0 = GPIO_DT_SPEC_GET(LED0_NODE, gpios);
static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(LED1_NODE, gpios);
static const struct gpio_dt_spec led2 = GPIO_DT_SPEC_GET(LED2_NODE, gpios);

// Global variables for continuous forest monitoring
static bool forest_monitoring_active = false;
static uint32_t gunshot_detections = 0;
static uint32_t chainsaw_detections = 0;
static uint32_t total_inferences = 0;

// Audio buffer management for real-time processing - removed large static buffer
static bool audio_buffer_ready = false;
static K_SEM_DEFINE(audio_ready_sem, 0, 1);

/**
 * @brief Dedicated audio capture thread - runs continuously
 */
static void audio_capture_thread(void) {
    // IMMEDIATE THREAD ENTRY DEBUG
    printk("CAPTURE: ========== THREAD STARTED ==========\n");
    k_sleep(K_MSEC(10)); // Ensure printk output
    
    uint32_t n_samples = EI_CLASSIFIER_SLICE_SIZE;
    uint32_t slice_time_ms = (uint32_t)((float)n_samples / EI_CLASSIFIER_FREQUENCY * 1000.0f);
    
    LOG_INF("🎙️  Audio capture thread started - slice size: %d samples", n_samples);
    
    uint32_t capture_count = 0;
    while (forest_monitoring_active) {
        capture_count++;
        printk("CAPTURE: Thread loop #%u starting (monitoring_active=%s)\n", 
               capture_count, forest_monitoring_active ? "true" : "false");
        
        // Visual indicator - Green LED flash before audio capture
        printk("CAPTURE: Setting green LED on...\n");
        gpio_pin_set_dt(&led1, 1);
        k_sleep(K_MSEC(50));
        printk("CAPTURE: Setting green LED off...\n");
        gpio_pin_set_dt(&led1, 0);
        
        printk("CAPTURE: Starting audio capture #%u...\n", capture_count);
        printk("CAPTURE: About to call ei_microphone_inference_start(%u, %u)...\n", n_samples, slice_time_ms);
        
        // PRE-FUNCTION DEBUG MARKERS
        printk("CAPTURE: ========== CALLING MICROPHONE START ==========\n");
        k_sleep(K_MSEC(10)); // Ensure printk output
        
        // Capture audio slice from VM3011
        bool mic_start_result = ei_microphone_inference_start(n_samples, slice_time_ms);
        
        printk("CAPTURE: ========== MICROPHONE START RETURNED ==========\n");
        printk("CAPTURE: ei_microphone_inference_start returned: %s\n", mic_start_result ? "true" : "false");
        
        if (mic_start_result == false) {
            LOG_ERR("Audio capture failed - retrying...");
            k_sleep(K_MSEC(100));
            continue;
        }
        
        // Wait for actual audio buffer to be ready (event-driven, not time-based)
        printk("CAPTURE: Audio capture started successfully, waiting for buffer ready signal (capture #%u)...\n", 
               capture_count);
        
        // Poll for buffer ready instead of fixed time wait - much more reliable!
        uint32_t poll_count = 0;
        uint32_t max_polls = 100; // 10 second timeout (100ms * 100)
        printk("CAPTURE: Polling for buffer ready (is_recording=%s)...\n", 
               ei_microphone_inference_is_recording() ? "true" : "false");
        
        while (ei_microphone_inference_is_recording() && poll_count < max_polls) {
            k_sleep(K_MSEC(100)); // Check every 100ms
            poll_count++;
            if (poll_count % 5 == 0) { // Log every 500ms
                printk("CAPTURE: Still waiting for buffer ready (poll #%u, is_recording=%s)\n", 
                       poll_count, ei_microphone_inference_is_recording() ? "true" : "false");
            }
        }
        
        if (poll_count >= max_polls) {
            printk("CAPTURE: WARNING - Buffer ready timeout after %u polls\n", poll_count);
            LOG_ERR("Audio buffer ready timeout - skipping this capture");
            // Don't signal processing thread on timeout
        } else {
            printk("CAPTURE: Buffer ready after %u polls (%ums) - audio data available!\n", 
                   poll_count, poll_count * 100);
            
            // CRITICAL: Only signal processing thread when buffer is actually ready!
            printk("CAPTURE: Audio ready, signaling processing thread...\n");
            audio_buffer_ready = true;
            k_sem_give(&audio_ready_sem);
            printk("CAPTURE: Semaphore given to processing thread\n");
            
            // CRITICAL: Wait for processing thread to consume the audio data before cleanup
            printk("CAPTURE: Waiting for processing thread to complete inference...\n");
            while (audio_buffer_ready) {
                k_sleep(K_MSEC(10)); // Wait for processing thread to set audio_buffer_ready = false
            }
            printk("CAPTURE: Processing thread completed, proceeding with cleanup\n");
        }
        
        // Clean up for next capture (only after processing is done)
        printk("CAPTURE: About to call ei_microphone_inference_end()...\n");
        ei_microphone_inference_end();
        printk("CAPTURE: Capture #%u complete, sleeping 50ms...\n", capture_count);
        
        // Audio capture rate (independent of processing)
        k_sleep(K_MSEC(50)); // 20Hz audio capture rate
    }
    
    LOG_INF("Audio capture thread stopped");
}

/**
 * @brief Process acoustic threat detection results
 */
static void process_threat_detection(ei_impulse_result_t *result) {
    float gunshot_confidence = 0.0f;
    float chainsaw_confidence = 0.0f;
    float background_confidence = 0.0f;
    
    // Extract confidence scores for each threat type
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        const char* label = ei_classifier_inferencing_categories[i];
        float confidence = result->classification[i].value;
        
        if (strstr(label, "gunshot") || strstr(label, "gun") || strstr(label, "shot")) {
            gunshot_confidence = confidence;
        } else if (strstr(label, "chainsaw") || strstr(label, "saw") || strstr(label, "cutting")) {
            chainsaw_confidence = confidence;
        } else if (strstr(label, "background") || strstr(label, "_background")) {
            background_confidence = confidence;
        }
    }
    
    // Threat detection thresholds for forest monitoring
    const float GUNSHOT_THRESHOLD = 0.7f;  // 70% confidence for gunshot alert
    const float CHAINSAW_THRESHOLD = 0.65f; // 65% confidence for chainsaw alert
    
    // Critical threat detection - GUNSHOT
    if (gunshot_confidence > GUNSHOT_THRESHOLD) {
        gunshot_detections++;
        LOG_WRN("🚨 GUNSHOT DETECTED! Confidence: %.1f%% (#%d)", 
                gunshot_confidence * 100.0f, gunshot_detections);
        
        // CRITICAL ALERT - Flash red LED rapidly
        for (int i = 0; i < 10; i++) {
            gpio_pin_set_dt(&led0, 1);
            k_sleep(K_MSEC(100));
            gpio_pin_set_dt(&led0, 0);
            k_sleep(K_MSEC(100));
        }
    }
    // Illegal logging detection - CHAINSAW  
    else if (chainsaw_confidence > CHAINSAW_THRESHOLD) {
        chainsaw_detections++;
        LOG_WRN("🪓 CHAINSAW DETECTED! Confidence: %.1f%% (#%d)", 
                chainsaw_confidence * 100.0f, chainsaw_detections);
        
        // LOGGING ALERT - Steady red LED
        gpio_pin_set_dt(&led0, 1);
        gpio_pin_set_dt(&led1, 0);
        gpio_pin_set_dt(&led2, 0);
    }
    // Normal forest sounds
    else {
        // Green LED for normal monitoring
        gpio_pin_set_dt(&led0, 0);
        gpio_pin_set_dt(&led1, 1);
        gpio_pin_set_dt(&led2, 0);
    }
    
    // Periodic status update
    if (total_inferences % 50 == 0) { // Every ~50 seconds at 1Hz inference
        LOG_INF("Forest Monitor Status: %d inferences, %d gunshots, %d chainsaws detected",
                total_inferences, gunshot_detections, chainsaw_detections);
    }
}

// Thread stacks - increased sizes to prevent stack overflow
#define AUDIO_CAPTURE_STACK_SIZE 4096  // Increased from 3072
#define AUDIO_PROCESSING_STACK_SIZE 6144

K_THREAD_STACK_DEFINE(audio_capture_stack, AUDIO_CAPTURE_STACK_SIZE);
K_THREAD_STACK_DEFINE(audio_processing_stack, AUDIO_PROCESSING_STACK_SIZE);

static struct k_thread audio_capture_thread_data;
static struct k_thread audio_processing_thread_data;

/**
 * @brief Audio Processing Thread - Handles ML inference
 */
static void audio_processing_thread_entry(void *arg1, void *arg2, void *arg3) {
    LOG_INF("🧠 Audio Processing Thread Started - ML Inference Engine");
    
    while (forest_monitoring_active) {
        printk("PROCESSING: Waiting for audio data (timeout 1000ms)...\n");
        
        // Wait for audio data to be ready
        if (k_sem_take(&audio_ready_sem, K_MSEC(1000)) != 0) {
            // Timeout - no audio data available, continue waiting
            printk("PROCESSING: Timeout waiting for audio data, retrying...\n");
            continue;
        }
        
        printk("PROCESSING: Received semaphore signal\n");
        
        if (!audio_buffer_ready) {
            printk("PROCESSING: Spurious wakeup - audio_buffer_ready is false\n");
            continue;  // Spurious wakeup
        }
        
        total_inferences++;
        printk("PROCESSING: Starting inference #%u\n", total_inferences);
        
        // Visual indicator - Blue LED double flash before ML inference
        gpio_pin_set_dt(&led2, 1);
        k_sleep(K_MSEC(100));
        gpio_pin_set_dt(&led2, 0);
        k_sleep(K_MSEC(50));
        gpio_pin_set_dt(&led2, 1);
        k_sleep(K_MSEC(100));
        gpio_pin_set_dt(&led2, 0);
        k_sleep(K_MSEC(50));
        
        // Set blue LED during processing
        gpio_pin_set_dt(&led2, 1);
        
        // Set up Edge Impulse inference signal
        signal_t signal;
        signal.total_length = EI_CLASSIFIER_SLICE_SIZE;
        signal.get_data = &ei_microphone_inference_get_data;
        
        ei_impulse_result_t result = {0};
        
        // Run ML inference
        EI_IMPULSE_ERROR ei_ret = run_classifier_continuous(&signal, &result, false);
        
        if (ei_ret == EI_IMPULSE_OK) {
            // Process results for forest threats
            process_threat_detection(&result);
            printk("DEBUG: Inference #%u completed successfully\n", total_inferences);
        } else {
            LOG_ERR("Inference #%u failed with error: %d", total_inferences, ei_ret);
        }
        
        // Turn off processing LED
        gpio_pin_set_dt(&led2, 0);
        
        // Mark audio buffer as consumed
        audio_buffer_ready = false;
        
        // Brief processing indicator
        k_sleep(K_MSEC(10));
    }
    
    LOG_INF("Audio Processing Thread Stopped");
}

/**
 * @brief Acoustic Guardian - Multi-threaded Forest Monitoring
 */
static void run_forest_acoustic_guardian(void) {
    printk("DEBUG: Entered run_forest_acoustic_guardian() successfully\n");
    
    LOG_INF("🌲 ACOUSTIC GUARDIAN - Forest Protection System Active 🌲");
    printk("DEBUG: First guardian log printed\n");
    
    LOG_INF("Monitoring for: Gunshots, Chainsaws, Illegal Activities");
    printk("DEBUG: Second guardian log printed\n");
    
    uint32_t n_samples = EI_CLASSIFIER_SLICE_SIZE;
    printk("DEBUG: n_samples = %u\n", n_samples);
    
    LOG_INF("Audio Analysis: %d samples @ %dHz (%.3fs windows)", 
            n_samples, EI_CLASSIFIER_FREQUENCY, (float)n_samples / EI_CLASSIFIER_FREQUENCY);
    printk("DEBUG: Audio analysis info printed\n");
    
    printk("DEBUG: Setting forest_monitoring_active = true\n");
    forest_monitoring_active = true;
    
    // Start audio capture thread (continuous background capture)
    printk("DEBUG: About to create audio capture thread...\n");
    k_thread_create(&audio_capture_thread_data, audio_capture_stack,
                    K_THREAD_STACK_SIZEOF(audio_capture_stack),
                    (k_thread_entry_t)audio_capture_thread,
                    NULL, NULL, NULL,
                    K_PRIO_COOP(5), 0, K_NO_WAIT);
    printk("DEBUG: Audio capture thread created, setting name...\n");
    k_thread_name_set(&audio_capture_thread_data, "audio_capture");
    printk("DEBUG: Audio capture thread name set\n");
    
    // Start audio processing thread (ML inference)
    printk("DEBUG: About to create audio processing thread...\n");
    k_thread_create(&audio_processing_thread_data, audio_processing_stack,
                    K_THREAD_STACK_SIZEOF(audio_processing_stack),
                    audio_processing_thread_entry,
                    NULL, NULL, NULL,
                    K_PRIO_COOP(6), 0, K_NO_WAIT);
    printk("DEBUG: Audio processing thread created, setting name...\n");
    k_thread_name_set(&audio_processing_thread_data, "audio_processing");
    printk("DEBUG: Audio processing thread name set\n");
    
    LOG_INF("✅ Multi-threaded Acoustic Guardian is now active!");
    LOG_INF("🎙️  Audio capture thread: Continuous VM3011 sampling");
    LOG_INF("🧠 Audio processing thread: ML threat detection");
    
    // Main monitoring loop - just status updates and LED management
    uint32_t status_counter = 0;
    while (forest_monitoring_active) {
        status_counter++;
        
        // Status update every 30 seconds
        if (status_counter % 30 == 0) {
            LOG_INF("Forest Monitor Status: %d inferences, %d gunshots, %d chainsaws detected",
                    total_inferences, gunshot_detections, chainsaw_detections);
        }
        
        // Heartbeat - green LED pulse every 5 seconds to show system alive
        if (status_counter % 5 == 0) {
            gpio_pin_set_dt(&led1, 1);
            k_sleep(K_MSEC(100));
            gpio_pin_set_dt(&led1, 0);
        }
        
        k_sleep(K_MSEC(1000)); // 1-second main loop
    }
    
    LOG_INF("Stopping Acoustic Guardian threads...");
}

int main(void) {
    int ret;
    
    // Very early logging to verify system boot
    printk("BOOT: System starting...\n");
    k_sleep(K_MSEC(100)); // Brief delay to ensure printk output
    
    printk("STEP 1: Basic GPIO test...\n");
    
    // Configure LEDs FIRST - minimal test
    if (!gpio_is_ready_dt(&led0) || !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2)) {
        printk("ERROR: LEDs not ready\n");
        return -1;
    }
    
    gpio_pin_configure_dt(&led0, GPIO_OUTPUT_ACTIVE);
    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_ACTIVE); 
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_ACTIVE);
    
    printk("STEP 2: LED startup sequence...\n");
    
    // Turn on all LEDs to show we're starting
    gpio_pin_set_dt(&led0, 1);
    gpio_pin_set_dt(&led1, 1);
    gpio_pin_set_dt(&led2, 1);
    k_sleep(K_MSEC(1000));
    
    // Turn off LEDs
    gpio_pin_set_dt(&led0, 0);
    gpio_pin_set_dt(&led1, 0);
    gpio_pin_set_dt(&led2, 0);
    
    printk("STEP 3: LEDs working - starting minimal test loop...\n");
    
    // Flash blue LED every second to show we're alive
    uint32_t loop_count = 0;
    while (loop_count < 10) {  // Test for 10 seconds only
        printk("ALIVE: Loop %u - system responsive\n", loop_count);
        
        // Blue LED heartbeat
        gpio_pin_set_dt(&led2, 1);
        k_sleep(K_MSEC(100));
        gpio_pin_set_dt(&led2, 0);
        k_sleep(K_MSEC(900));
        
        loop_count++;
    }
    
    printk("STEP 4: Basic test completed - now testing microphone init...\n");
    
    // Test microphone initialization
    if (!ei_microphone_init()) {
        printk("ERROR: Microphone init failed\n");
        // Flash red LED to indicate error
        for (int i = 0; i < 10; i++) {
            gpio_pin_set_dt(&led0, 1);
            k_sleep(K_MSEC(200));
            gpio_pin_set_dt(&led0, 0);
            k_sleep(K_MSEC(200));
        }
        return -1;
    }
    
    printk("SUCCESS: Microphone initialized\n");
    
    printk("STEP 5: Testing Edge Impulse classifier init...\n");
    
    // Test Edge Impulse initialization
    run_classifier_init();
    printk("SUCCESS: Edge Impulse classifier initialized\n");
    
    // Turn off all LEDs
    gpio_pin_set_dt(&led0, 0);
    gpio_pin_set_dt(&led1, 0);
    gpio_pin_set_dt(&led2, 0);
    
    LOG_INF("Hardware initialization complete");
    printk("BOOT: LEDs configured, moving to model info...\n");
    
    // Display Edge Impulse model information
    LOG_INF("=== Edge Impulse Model Information ===");
    LOG_INF("Model name: %s", EI_CLASSIFIER_PROJECT_NAME);
    LOG_INF("Model ID: %d", EI_CLASSIFIER_PROJECT_ID);
    LOG_INF("Model owner: %s", EI_CLASSIFIER_PROJECT_OWNER);
    LOG_INF("Sample rate: %d Hz", EI_CLASSIFIER_FREQUENCY);
    LOG_INF("Raw sample count: %d", EI_CLASSIFIER_RAW_SAMPLE_COUNT);
    LOG_INF("Label count: %d", EI_CLASSIFIER_LABEL_COUNT);
    
    // Display all labels
    LOG_INF("Model labels:");
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        LOG_INF("  [%d]: %s", i, ei_classifier_inferencing_categories[i]);
    }
    LOG_INF("Labels display complete");
    printk("BOOT: Model info displayed, moving to microphone init...\n");
    
    // System initialization complete - activate forest monitoring
    printk("STEP 6: All systems ready - activating Acoustic Guardian...\n");
    
    // Brief delay to ensure all systems are stable (using shorter sleeps to avoid stack issues)
    printk("DEBUG: Starting stability delay (4 x 500ms)...\n");
    for (int i = 0; i < 4; i++) {
        printk("DEBUG: Delay step %d/4...\n", i + 1);
        k_sleep(K_MSEC(500));
    }
    printk("DEBUG: Stability delay completed\n");
    
    // Activate the full forest protection system
    printk("DEBUG: About to call run_forest_acoustic_guardian()...\n");
    run_forest_acoustic_guardian();
    printk("DEBUG: run_forest_acoustic_guardian() returned (should not happen)\n");
    
    return 0;
}
