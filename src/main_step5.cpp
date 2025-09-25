/* Step 5: Edge Impulse includes + init test - KNOWN WORKING VERSION */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <stdio.h>

// Edge Impulse SDK files (for testing compatibility)
#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "model-parameters/model_metadata.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

// LED nodes (corrected for Thingy53)
#define LED0_NODE DT_ALIAS(led0)
#define LED1_NODE DT_ALIAS(led1) 
#define LED2_NODE DT_ALIAS(led2)

static const struct gpio_dt_spec led0 = GPIO_DT_SPEC_GET(LED0_NODE, gpios);
static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(LED1_NODE, gpios);
static const struct gpio_dt_spec led2 = GPIO_DT_SPEC_GET(LED2_NODE, gpios);

// VM3011 enable pin (P0.25) - for future use
#define VM3011_ENABLE_PIN 25

int main(void) {
    LOG_INF("=== STEP 5: Edge Impulse compatibility test ===");
    LOG_INF("nRF Connect SDK v2.9.2 - Nordic Thingy53");
    
    // Configure LEDs
    if (!gpio_is_ready_dt(&led0) || !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2)) {
        LOG_ERR("LEDs not ready");
        return -1;
    }
    
    gpio_pin_configure_dt(&led0, GPIO_OUTPUT_ACTIVE);
    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_ACTIVE); 
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_ACTIVE);
    
    // Turn on all LEDs to show we're starting
    gpio_pin_set_dt(&led0, 1);
    gpio_pin_set_dt(&led1, 1);
    gpio_pin_set_dt(&led2, 1);
    k_sleep(K_MSEC(1000));
    
    // Turn off all LEDs
    gpio_pin_set_dt(&led0, 0);
    gpio_pin_set_dt(&led1, 0);
    gpio_pin_set_dt(&led2, 0);
    
    LOG_INF("Hardware initialization complete");
    
    // Test Edge Impulse model metadata loading
    LOG_INF("Testing Edge Impulse model metadata...");
    LOG_INF("Model name: %s", ei_get_project_name());
    LOG_INF("Model ID: %d", ei_get_project_id());
    LOG_INF("Model owner: %s", ei_get_project_owner());
    LOG_INF("Sample rate: %d Hz", EI_CLASSIFIER_FREQUENCY);
    LOG_INF("Sample length: %d ms", EI_CLASSIFIER_RAW_SAMPLES_PER_FRAME);
    LOG_INF("Raw sample count: %d", EI_CLASSIFIER_RAW_SAMPLE_COUNT);
    LOG_INF("Label count: %d", EI_CLASSIFIER_LABEL_COUNT);
    
    // Display all labels
    LOG_INF("Model labels:");
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        LOG_INF("  [%d]: %s", i, ei_classifier_inferencing_categories[i]);
    }
    
    LOG_INF("Edge Impulse model loaded successfully!");
    
    // Main loop - blink LEDs to show everything is working
    int counter = 0;
    while (1) {
        // Cycle through LEDs
        gpio_pin_set_dt(&led0, counter % 3 == 0);
        gpio_pin_set_dt(&led1, counter % 3 == 1);
        gpio_pin_set_dt(&led2, counter % 3 == 2);
        
        LOG_INF("Step 5 running - cycle %d", counter);
        
        k_sleep(K_MSEC(2000));
        counter++;
    }
    
    return 0;
}
