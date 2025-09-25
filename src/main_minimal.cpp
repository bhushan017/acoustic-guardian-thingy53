/* Minimal test firmware - just LEDs and logging for hardware validation */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(minimal_test, LOG_LEVEL_INF);

// GPIO specifications for Thingy53 LEDs
static const struct gpio_dt_spec red_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(redled), gpios, {0});
static const struct gpio_dt_spec blue_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(blueled), gpios, {0});
static const struct gpio_dt_spec green_led = GPIO_DT_SPEC_GET_OR(DT_ALIAS(greenled), gpios, {0});

// Simple LED control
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

int main(void) {
    LOG_INF("=== MINIMAL HARDWARE TEST STARTING ===");
    LOG_INF("Build time: %s %s", __DATE__, __TIME__);
    LOG_INF("Zephyr version: %s", KERNEL_VERSION_STRING);
    
    // Test basic logging first
    LOG_INF("Step 1: Basic logging works");
    k_msleep(100);
    
    // Initialize LEDs with error checking
    LOG_INF("Step 2: Initializing LEDs...");
    
    bool red_ok = false, green_ok = false, blue_ok = false;
    
    if (device_is_ready(red_led.port)) {
        if (gpio_pin_configure_dt(&red_led, GPIO_OUTPUT_INACTIVE) == 0) {
            red_ok = true;
            LOG_INF("RED LED: OK");
        } else {
            LOG_ERR("RED LED: Configure failed");
        }
    } else {
        LOG_ERR("RED LED: Device not ready");
    }
    
    if (device_is_ready(green_led.port)) {
        if (gpio_pin_configure_dt(&green_led, GPIO_OUTPUT_INACTIVE) == 0) {
            green_ok = true;
            LOG_INF("GREEN LED: OK");
        } else {
            LOG_ERR("GREEN LED: Configure failed");
        }
    } else {
        LOG_ERR("GREEN LED: Device not ready");
    }
    
    if (device_is_ready(blue_led.port)) {
        if (gpio_pin_configure_dt(&blue_led, GPIO_OUTPUT_INACTIVE) == 0) {
            blue_ok = true;
            LOG_INF("BLUE LED: OK");
        } else {
            LOG_ERR("BLUE LED: Configure failed");
        }
    } else {
        LOG_ERR("BLUE LED: Device not ready");
    }
    
    LOG_INF("LED Status: Red=%s, Green=%s, Blue=%s", 
            red_ok ? "OK" : "FAIL", 
            green_ok ? "OK" : "FAIL", 
            blue_ok ? "OK" : "FAIL");
    
    k_msleep(500);
    
    // Test LED blinking pattern
    LOG_INF("Step 3: Starting LED test pattern...");
    
    int cycle = 0;
    while (1) {
        cycle++;
        
        // Cycle through different LED patterns
        switch (cycle % 8) {
            case 0:
                set_leds(false, false, false); // All off
                LOG_INF("Cycle %d: All LEDs OFF", cycle);
                break;
            case 1:
                set_leds(true, false, false);  // Red only
                LOG_INF("Cycle %d: RED LED ON", cycle);
                break;
            case 2:
                set_leds(false, true, false);  // Green only  
                LOG_INF("Cycle %d: GREEN LED ON", cycle);
                break;
            case 3:
                set_leds(false, false, true);  // Blue only
                LOG_INF("Cycle %d: BLUE LED ON", cycle);
                break;
            case 4:
                set_leds(true, true, false);   // Red + Green
                LOG_INF("Cycle %d: RED + GREEN LEDs ON", cycle);
                break;
            case 5:
                set_leds(true, false, true);   // Red + Blue
                LOG_INF("Cycle %d: RED + BLUE LEDs ON", cycle);
                break;
            case 6:
                set_leds(false, true, true);   // Green + Blue
                LOG_INF("Cycle %d: GREEN + BLUE LEDs ON", cycle);
                break;
            case 7:
                set_leds(true, true, true);    // All on
                LOG_INF("Cycle %d: ALL LEDs ON", cycle);
                break;
        }
        
        k_msleep(1000); // 1 second per pattern
        
        // Every 10 cycles, print system info
        if (cycle % 10 == 0) {
            LOG_INF("=== System Status (Cycle %d) ===", cycle);
            LOG_INF("Uptime: %u ms", k_uptime_get_32());
            LOG_INF("Free heap: %zu bytes", k_heap_free_get(&k_malloc_heap));
            LOG_INF("Thread: %s, Priority: %d", k_thread_name_get(k_current_get()), k_thread_priority_get(k_current_get()));
            
            // Test if serial/USB is working
            printk("PRINTK: Cycle %d - USB/Serial working\n", cycle);
        }
        
        // Flash all LEDs quickly every 30 seconds for visual confirmation
        if (cycle % 30 == 0) {
            LOG_INF("=== VISUAL CONFIRMATION FLASH ===");
            for (int flash = 0; flash < 5; flash++) {
                set_leds(true, true, true);
                k_msleep(100);
                set_leds(false, false, false);
                k_msleep(100);
            }
            LOG_INF("=== FLASH COMPLETE ===");
        }
    }
    
    return 0;
}
