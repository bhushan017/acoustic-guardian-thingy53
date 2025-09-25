/* Progressive test firmware - Add features step by step to find crash point */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <string.h>

LOG_MODULE_REGISTER(progressive_test, LOG_LEVEL_INF);

// STEP 1: Only basic includes and LEDs (known working)
// STEP 2: Add Edge Impulse includes (test if they cause crash)
// STEP 3: Add microphone includes 
// STEP 4: Add actual Edge Impulse initialization
// STEP 5: Add microphone initialization
// STEP 6: Add inference threading

// Current step: 3 - Test microphone driver includes
#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "model-parameters/model_metadata.h"

// Microphone driver (test if this causes crash)
#include "ei_microphone_zephyr.h"

// LED definitions for Thingy53
static const struct gpio_dt_spec red_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led0), gpios, {0});
static const struct gpio_dt_spec green_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led1), gpios, {0});
static const struct gpio_dt_spec blue_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(led2), gpios, {0});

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

static void startup_flash(void) {
    LOG_INF("Startup LED flash sequence...");
    for (int i = 0; i < 5; i++) {
        set_leds(true, true, true);
        k_msleep(150);
        set_leds(false, false, false);
        k_msleep(150);
    }
}

int main(void) {
    LOG_INF("=== PROGRESSIVE TEST - STEP 6: Microphone Inference Startup ===");
    LOG_INF("Testing if microphone inference startup causes crash...");
    
    // Test basic logging first
    LOG_INF("Step 1: Basic logging works");
    k_msleep(100);
    
    // Initialize LEDs
    LOG_INF("Step 2: Initializing LEDs...");
    if (!device_is_ready(red_led.port) || !device_is_ready(green_led.port) || !device_is_ready(blue_led.port)) {
        LOG_ERR("LED GPIO not ready");
        return -1;
    }
    
    gpio_pin_configure_dt(&red_led, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&green_led, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&blue_led, GPIO_OUTPUT_INACTIVE);
    LOG_INF("LEDs initialized successfully");
    
    // Test Edge Impulse constants
    LOG_INF("Step 3: Testing Edge Impulse SDK constants...");
    LOG_INF("EI_CLASSIFIER_FREQUENCY: %d", EI_CLASSIFIER_FREQUENCY);
    LOG_INF("EI_CLASSIFIER_RAW_SAMPLE_COUNT: %d", EI_CLASSIFIER_RAW_SAMPLE_COUNT);
    LOG_INF("EI_CLASSIFIER_LABEL_COUNT: %d", EI_CLASSIFIER_LABEL_COUNT);
    LOG_INF("EI_CLASSIFIER_SLICE_SIZE: %d", EI_CLASSIFIER_SLICE_SIZE);
    
    // STEP 4: Initialize Edge Impulse classifier
    LOG_INF("Step 4: Initializing Edge Impulse classifier...");
    run_classifier_init(); // This function returns void, not an error code
    LOG_INF("*** Edge Impulse classifier initialized successfully! ***");
    
    // STEP 5: Initialize VM3011 microphone (SUSPECTED CRASH POINT)
    LOG_INF("Step 5: Initializing VM3011 microphone...");
    
    if (!ei_microphone_init()) {
        LOG_ERR("*** MICROPHONE INIT FAILED - This might be the crash cause! ***");
        return -1;
    }
    LOG_INF("*** VM3011 microphone initialized successfully! ***");
    
    // STEP 6: Start microphone inference (HIGH RISK CRASH POINT)
    LOG_INF("Step 6: Starting microphone inference...");
    
    // Use smaller slice size for testing (4000 samples = 250ms at 16kHz)
    if (!ei_microphone_inference_start(4000, 250)) {
        LOG_ERR("*** MICROPHONE INFERENCE START FAILED - This is likely the crash! ***");
        return -1;
    }
    LOG_INF("*** Microphone inference started successfully! ***");
    
    startup_flash();
    
    LOG_INF("Step 5: Starting main loop...");
    
    int cycle = 0;
    while (1) {
        cycle++;
        
        // Cycle through LED patterns to show we're alive
        switch (cycle % 7) {
            case 0: set_leds(false, false, false); break; // All off
            case 1: set_leds(true, false, false); break;  // Red
            case 2: set_leds(false, true, false); break;  // Green
            case 3: set_leds(false, false, true); break;  // Blue
            case 4: set_leds(true, true, false); break;   // Red + Green
            case 5: set_leds(true, false, true); break;   // Red + Blue
            case 6: set_leds(false, true, true); break;   // Green + Blue
        }
        
        LOG_INF("Progressive Test Cycle %d - Microphone inference startup OK", cycle);
        
        // Every 10 cycles, print system info
        if (cycle % 10 == 0) {
            LOG_INF("=== System Status (Cycle %d) ===", cycle);
            LOG_INF("Uptime: %u ms", k_uptime_get_32());
            LOG_INF("Edge Impulse + Microphone + Inference startup completed successfully");
            printk("PRINTK: Cycle %d - USB/Serial working\n", cycle);
        }
        
        k_msleep(1000);
    }
    
    return 0;
}
