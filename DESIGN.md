# 🔵 BLE Alert Transmission System - Design Document

**Acoustic Guardian Forest Protection System - BLE Enhancement**

## 1. System Overview

### Current System Architecture
```
┌─────────────────────────────────────────────────────────────┐
│                    EXISTING SYSTEM                          │
├─────────────────────────────────────────────────────────────┤
│  VM3011 Microphone → Audio Capture Thread                   │
│            ↓                                                │
│  Audio Buffer → Audio Processing Thread                     │
│            ↓                                                │
│  Edge Impulse ML → Threat Detection                         │
│            ↓                                                │
│  LED Indicators → Visual Alerts                             │
└─────────────────────────────────────────────────────────────┘
```

### Enhanced System with BLE
```
┌─────────────────────────────────────────────────────────────┐
│                   ENHANCED SYSTEM                           │
├─────────────────────────────────────────────────────────────┤
│  VM3011 Microphone → Audio Capture Thread                   │
│            ↓                                                │
│  Audio Buffer → Audio Processing Thread                     │
│            ↓                                                │
│  Edge Impulse ML → Threat Detection                         │
│            ↓                 ↓                              │
│  LED Indicators    BLE Alert Transmission Thread ← NEW     │
│            ↓                 ↓                              │
│  Visual Alerts     BLE Advertisement Burst                  │
│                              ↓                              │
│                    Smartphone App Notification              │
└─────────────────────────────────────────────────────────────┘
```

## 2. Design Requirements

### Functional Requirements
- **FR1**: Transmit BLE alerts immediately upon threat detection (gunshot/chainsaw)
- **FR2**: Include threat type, confidence level, timestamp, and sensor ID in alerts
- **FR3**: Maintain existing audio processing and LED indication functionality
- **FR4**: Support connectionless BLE advertising for multiple receivers
- **FR5**: Minimize power consumption impact (<5% increase)
- **FR6**: Provide reliable alert delivery in forest environments

### Non-Functional Requirements
- **NFR1**: Alert transmission latency < 200ms from threat detection
- **NFR2**: BLE transmission range ≥ 100m in forest conditions
- **NFR3**: Battery life impact ≤ 10% with typical alert frequency
- **NFR4**: Thread-safe integration with existing multi-threaded architecture
- **NFR5**: Robust operation in Nordic Connect SDK v2.9.2 environment

## 3. Architecture Design

### 3.1 Thread Architecture
```
┌─────────────────────────────────────────────────────────────┐
│                    MAIN THREAD                              │
│                 (Initialization)                            │
└─────────────────┬───────────────────────────────────────────┘
                  │
    ┌─────────────┼─────────────┬─────────────────────────────┐
    │             │             │                             │
┌───▼────┐   ┌────▼────┐   ┌────▼──────────┐         ┌──────▼──┐
│ AUDIO  │   │ AUDIO   │   │  BLE ALERT    │         │  MAIN   │
│CAPTURE │◄──┤PROCESS  │──►│ TRANSMISSION  │ ◄────── │ MONITOR │
│THREAD  │   │ THREAD  │   │   THREAD      │         │ THREAD  │
│(Prio5) │   │(Prio 6) │   │  (Prio 7)     │         │(Prio 0) │
└────────┘   └─────────┘   └───────────────┘         └─────────┘
     │            │                │                       │
     ▼            ▼                ▼                       ▼
VM3011 Audio   ML Inference    BLE Radio            Status Updates
Collection     & Detection     Advertisement         & Heartbeat
```

### 3.2 Communication Flow
```
Threat Detection Event Flow:
┌─────────────────┐    ┌──────────────────┐    ┌─────────────────┐
│ Audio Process   │    │  BLE Alert       │    │ Smartphone      │
│ Thread          │    │  Thread          │    │ App             │
└─────────────────┘    └──────────────────┘    └─────────────────┘
         │                       │                        │
         │ 1. Threat Detected    │                        │
         ├──────────────────────►│                        │
         │    (via queue)        │                        │
         │                       │ 2. Start BLE Burst     │
         │                       ├───────────────────────►│
         │                       │   (5x rapid + 30s)    │
         │                       │                        │
         │ 3. LED Alert          │ 4. Parse Alert         │
         ├───────────────────────┼───────────────────────►│
         │   (parallel)          │   (threat type +       │
         │                       │    confidence)         │
         │                       │                        │
         │                       │ 5. User Notification   │
         │                       │ ──────────────────────►│
```

### 3.3 Data Structures

#### BLE Advertisement Packet Structure
```c
#define AG_COMPANY_ID           0xFFFF  // Placeholder - register proper ID
#define AG_ALERT_SIGNATURE      0xAG    // "Acoustic Guardian" signature
#define AG_PROTOCOL_VERSION     0x01    // Version 1

typedef struct {
    // BLE Standard Header (3 bytes)
    uint8_t length_flags;               // 0x02
    uint8_t type_flags;                 // 0x01  
    uint8_t flags;                      // 0x06 (General discoverable)
    
    // Manufacturer Specific Data Header (3 bytes)
    uint8_t length_mfg;                 // 0x17 (23 bytes payload)
    uint8_t type_mfg;                   // 0xFF
    uint16_t company_id;                // AG_COMPANY_ID
    
    // Acoustic Guardian Alert Payload (20 bytes)
    uint8_t alert_signature;            // AG_ALERT_SIGNATURE
    uint8_t protocol_version;           // AG_PROTOCOL_VERSION
    uint8_t threat_type;                // THREAT_GUNSHOT=0x01, THREAT_CHAINSAW=0x02
    uint8_t confidence_level;           // 0-100 percentage
    uint32_t timestamp;                 // Unix timestamp (4 bytes)
    uint16_t sensor_id;                 // Unique device identifier
    uint32_t sequence_number;           // Alert counter (4 bytes)
    uint8_t battery_level;              // 0-100 percentage
    int8_t tx_power;                    // Transmission power level
    uint16_t reserved;                  // Future use
    uint8_t checksum;                   // XOR checksum
} __packed acoustic_alert_adv_t;
```

#### Threat Alert Queue Message
```c
typedef struct {
    uint8_t threat_type;        // THREAT_GUNSHOT or THREAT_CHAINSAW
    float confidence_level;     // 0.0 - 1.0
    uint32_t detection_time;    // Timestamp of detection
    uint32_t inference_count;   // Current inference number
} threat_alert_msg_t;

#define THREAT_GUNSHOT          0x01
#define THREAT_CHAINSAW         0x02
#define THREAT_UNKNOWN          0xFF

#define ALERT_QUEUE_SIZE        10      // Maximum pending alerts
```

## 4. Component Design

### 4.1 BLE Alert Transmission Thread

#### Thread Configuration
```c
#define BLE_ALERT_STACK_SIZE    2048
#define BLE_ALERT_THREAD_PRIO   K_PRIO_COOP(7)  // Lower priority than ML processing

K_THREAD_STACK_DEFINE(ble_alert_stack, BLE_ALERT_STACK_SIZE);
static struct k_thread ble_alert_thread_data;
```

#### Thread State Machine
```
┌─────────────┐    Alert Queue    ┌─────────────────┐
│    IDLE     │ ────────────────► │ PREPARING_ALERT │
│             │    Not Empty      │                 │
└─────────────┘                   └─────────────────┘
      ▲                                      │
      │                                      ▼
      │ Alert Complete              ┌─────────────────┐
      │                             │ TRANSMITTING    │
      │                             │    (30 seconds) │
      │                             └─────────────────┘
      │                                      │
      │ ◄────────────────────────────────────┘
      │        Burst Complete
```

#### Alert Transmission Pattern
```c
// Alert burst pattern for reliable delivery
typedef struct {
    uint32_t initial_burst_count;   // 5 rapid transmissions
    uint32_t initial_interval_ms;   // 20ms between initial bursts
    uint32_t sustained_interval_ms; // 200ms for sustained transmission
    uint32_t total_duration_ms;     // 30000ms (30 seconds)
    int8_t tx_power_dbm;           // +4dBm for maximum range
} alert_transmission_config_t;

static const alert_transmission_config_t alert_config = {
    .initial_burst_count = 5,
    .initial_interval_ms = 20,
    .sustained_interval_ms = 200,
    .total_duration_ms = 30000,
    .tx_power_dbm = 4
};
```

### 4.2 BLE Configuration Requirements

#### Nordic Connect SDK v2.9.2 Configuration (`prj.conf`)
*Simplified for advertising-only BLE (no connections)*

```ini
# Existing configurations (keep all)
CONFIG_USB_DEVICE_STACK=y
CONFIG_USB_CDC_ACM=y
CONFIG_NRFX_PDM0=y

# Basic BLE broadcaster configuration  
CONFIG_BT=y
CONFIG_BT_BROADCASTER=y                     # Advertising only
CONFIG_BT_DEVICE_NAME="AcousticGuardian"    
CONFIG_BT_DEVICE_APPEARANCE=833
CONFIG_BT_MAX_CONN=0                        # No connections needed

# BLE advertising optimization
CONFIG_BT_ADV_PROV=y
CONFIG_BT_CTLR_TX_PWR_PLUS_4=y              # Maximum range
CONFIG_BT_CTLR_ADV_EXT=n                    # Standard advertising

# Minimal BLE buffer configuration
CONFIG_BT_BUF_ACL_RX_SIZE=27                # Minimal (no connections)
CONFIG_BT_BUF_ACL_TX_SIZE=27                # Minimal (no connections)  
CONFIG_BT_CTLR_RX_BUFFERS=1                 # Minimal
CONFIG_BT_CTLR_TX_BUFFERS=1                 # Minimal

# Memory optimizations
CONFIG_HEAP_MEM_POOL_SIZE=32768             # Reduced (no GATT stack)
CONFIG_BT_RX_STACK_SIZE=1024                # Reduced (advertising only)

# Logging (existing)
CONFIG_LOG=y
CONFIG_LOG_MODE_DEFERRED=y
CONFIG_LOG_PRINTK=y
CONFIG_LOG_BACKEND_RTT=y
CONFIG_USE_SEGGER_RTT=y
CONFIG_SEGGER_RTT_BUFFER_SIZE_UP=4096
```

#### Board Configuration (`thingy53_nrf5340_cpuapp.conf`)
*Keep existing sensor configs, add minimal BLE*

```ini
# Existing sensor configurations (keep all unchanged)
CONFIG_VM3011=y
CONFIG_VM3011_PDM_BUFFER_SIZE=1600
CONFIG_AUDIO=y
CONFIG_AUDIO_DMIC=y

# BLE power optimization  
CONFIG_BT_CTLR_TX_PWR_PLUS_4=y

# USB CDC (existing)
CONFIG_USB_DEVICE_STACK=y
CONFIG_USB_DEVICE_PRODUCT="Acoustic Guardian Thingy:53"
```

### 4.3 Simplified BLE Alert Broadcasting

**Focus: Connectionless advertising only - no GATT services or connections needed**

#### Core Implementation Strategy
1. **BLE Broadcaster role only** (CONFIG_BT_BROADCASTER=y)
2. **No connections** (CONFIG_BT_MAX_CONN=0)
3. **Alert data in advertising payload** for immediate transmission
4. **Testable with nRF Connect app** (no custom mobile app needed)

#### Alert Data Structure (Simplified)
```c
// Streamlined alert packet for advertising payload
struct threat_alert_adv {
    uint8_t alert_type;      // 0x01=gunshot, 0x02=chainsaw  
    uint8_t confidence;      // 0-100%
    uint32_t timestamp;      // Unix timestamp
    uint16_t device_id;      // Unique sensor ID
    uint8_t sequence_num;    // Alert counter (0-255)
} __packed;

#define THREAT_GUNSHOT    0x01
#define THREAT_CHAINSAW   0x02
```

#### BLE Alert Thread (Simplified)
```c
static void ble_alert_thread(void *arg1, void *arg2, void *arg3)
{
    struct threat_alert_adv alert_data;
    int rc;
    
    while (1) {
        // Wait for threat detection signal
        k_msgq_get(&threat_alert_queue, &alert_data, K_FOREVER);
        
        LOG_INF("🔵 Broadcasting threat alert: type=%d, conf=%d%%", 
                alert_data.alert_type, alert_data.confidence);
        
        // Build advertising data with threat info
        static uint8_t manuf_data[10];
        manuf_data[0] = 0xAG;  // Acoustic Guardian signature
        memcpy(&manuf_data[1], &alert_data, sizeof(alert_data));
        
        struct bt_data ad[] = {
            BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
            BT_DATA_BYTES(BT_DATA_NAME_COMPLETE, 'A', 'G', '_', 'A', 'L', 'E', 'R', 'T'),
            BT_DATA(BT_DATA_MANUFACTURER_DATA, manuf_data, sizeof(manuf_data))
        };
        
        // Start high-frequency advertising burst
        struct bt_le_adv_param param = {
            .options = BT_LE_ADV_OPT_USE_NAME,
            .interval_min = BT_GAP_ADV_FAST_INT_MIN_1,  // 20ms intervals
            .interval_max = BT_GAP_ADV_FAST_INT_MAX_1,  // 30ms intervals
        };
        
        rc = bt_le_adv_start(&param, ad, ARRAY_SIZE(ad), NULL, 0);
        if (rc) {
            LOG_ERR("❌ BLE advertising failed: %d", rc);
            continue;
        }
        
        // Broadcast for 30 seconds
        LOG_INF("🔵 Alert broadcasting for 30 seconds...");
        k_sleep(K_SECONDS(30));
        
        // Stop advertising
        bt_le_adv_stop();
        LOG_INF("✅ Alert broadcast complete");
    }
}
```

#### Testing with nRF Connect App
```
nRF Connect Mobile App Testing:
1. Open nRF Connect app
2. Start scanning for BLE devices  
3. Trigger threat detection on Acoustic Guardian
4. Look for device "AG_ALERT" in scan results
5. Tap device to see advertising data
6. Verify manufacturer data contains:
   - 0xAG signature
   - Alert type (01=gunshot, 02=chainsaw) 
   - Confidence level (0-100)
   - Timestamp and sequence number
```

### 4.4 Integration Points

#### Modified `process_threat_detection()` Function
```c
// Add BLE alert trigger after existing LED logic
static void process_threat_detection(ei_impulse_result_t *result) {
    // ... existing confidence extraction logic ...
    
    bool threat_detected = false;
    uint8_t threat_type = THREAT_UNKNOWN;
    float threat_confidence = 0.0f;
    
    // Critical threat detection - GUNSHOT
    if (gunshot_confidence > GUNSHOT_THRESHOLD) {
        threat_detected = true;
        threat_type = THREAT_GUNSHOT;
        threat_confidence = gunshot_confidence;
        
        gunshot_detections++;
        LOG_WRN("🚨 GUNSHOT DETECTED! Confidence: %.1f%% (#%d)", 
                gunshot_confidence * 100.0f, gunshot_detections);
        
        // ... existing LED logic ...
    }
    // Illegal logging detection - CHAINSAW  
    else if (chainsaw_confidence > CHAINSAW_THRESHOLD) {
        threat_detected = true;
        threat_type = THREAT_CHAINSAW;
        threat_confidence = chainsaw_confidence;
        
        chainsaw_detections++;
        LOG_WRN("🪓 CHAINSAW DETECTED! Confidence: %.1f%% (#%d)", 
                chainsaw_confidence * 100.0f, chainsaw_detections);
        
        // ... existing LED logic ...
    }
    
    // NEW: Send BLE alert if threat detected
    if (threat_detected) {
        send_ble_threat_alert(threat_type, threat_confidence);
    }
    
    // ... rest of existing logic ...
}
```

## 5. Simplified Implementation Plan

### Phase 1: Basic BLE Advertising (1 session)
**Objective: Get BLE advertising working with static data**

**Files to modify:**
- `prj.conf` - Add simplified BLE broadcaster configs
- `main.cpp` - Add BLE initialization

**Tasks:**
1. Add minimal BLE configuration (broadcaster only)
2. Initialize BLE stack in main() 
3. Test basic advertising with device name "AcousticGuardian"
4. Verify discovery in nRF Connect app

**Success criteria:**
- Device appears in nRF Connect app as "AcousticGuardian"
- No initialization errors in logs
- System boots and ML processing still works

### Phase 2: Alert Queue & Thread (1 session) 
**Objective: Create BLE alert thread and message queue**

**Files to modify:**
- `main.cpp` - Add BLE alert thread and queue

**Tasks:**
1. Create `threat_alert_queue` message queue
2. Implement `ble_alert_thread()` function
3. Add `send_ble_threat_alert()` helper function
4. Test with dummy alert data

**Success criteria:**
- BLE thread starts without errors
- Can send dummy alert to queue
- Thread processes queue messages
- Advertising starts/stops correctly

### Phase 3: Threat Integration (1 session)
**Objective: Connect ML threat detection to BLE alerts**

**Files to modify:**
- `main.cpp` - Modify `process_threat_detection()` function

**Tasks:**
1. Add BLE alert trigger in gunshot/chainsaw detection  
2. Package threat data (type, confidence, timestamp)
3. Send to BLE alert queue
4. Test with real threat detection

**Success criteria:**
- Gunshot detection triggers BLE advertising
- Chainsaw detection triggers BLE advertising  
- Alert data visible in nRF Connect app
- 30-second advertising burst works

### Phase 4: Testing & Validation (1 session)
**Objective: Validate complete system functionality**

**Tasks:**
1. Test alert reception range (how far can nRF Connect detect?)
2. Verify multiple alerts don't interfere
3. Check power consumption impact
4. Validate ML processing isn't affected

**Success criteria:**
- Alert detection range ≥ 10m (indoor testing)
- Multiple alerts processed correctly  
- Power consumption increase ≤ 5%
- ML accuracy remains at 87%+

## 6. Power Consumption Analysis

### Current System Power Profile
```
Audio Capture Thread:    ~15mA continuous
ML Processing Thread:    ~25mA during inference (2-3s)
LED Indicators:         ~2mA when active
Base System:            ~8mA
Total Normal:           ~23-33mA
```

### BLE Enhancement Impact
```
BLE Stack Idle:         ~0.5mA additional
Alert Transmission:     ~8mA for 30 seconds per alert
Daily Impact (10 alerts): 10 × 30s × 8mA = 0.067mAh
Percentage Impact:      <0.5% of daily consumption
```

### Expected Battery Life
```
1000mAh Battery:
- Current System: ~30-43 hours continuous
- With BLE Alerts: ~30-42 hours continuous  
- Impact: <3% reduction in battery life
```

## 7. Testing Strategy

### Unit Testing
1. **BLE Packet Encoding**: Verify alert packet structure and checksum
2. **Alert Queue Management**: Test queue overflow and message ordering
3. **Threat Detection Integration**: Validate alert triggering conditions
4. **Power Management**: Measure BLE radio on/off timing

### Integration Testing
1. **Multi-thread Coordination**: Ensure no race conditions between threads
2. **Memory Management**: Verify no memory leaks in BLE operations
3. **Error Handling**: Test BLE stack failure recovery
4. **Performance Impact**: Validate ML processing isn't affected

### Field Testing
1. **Range Testing**: Measure alert reception range in forest conditions
2. **Reliability Testing**: Test alert delivery success rate
3. **Battery Life Testing**: Long-term power consumption validation
4. **Multi-device Testing**: Multiple sensors + multiple receivers

```

## 7. Simplified Migration Strategy

### 7.1 Why Simplified Approach is Better

**Advantages of Advertising-Only BLE:**
- ✅ **Minimal code changes** - No complex GATT service porting needed
- ✅ **Lower risk** - Broadcaster role is simplest BLE configuration  
- ✅ **Faster implementation** - Can be done in 1-2 days vs 1-2 weeks
- ✅ **Easy testing** - nRF Connect app can immediately show results
- ✅ **Lower memory usage** - No connection handling or GATT stack
- ✅ **Better for forest deployment** - No pairing/bonding complications

### 7.2 Configuration Porting Strategy

**From v2.4.0 to v2.9.2 (Simplified):**
```ini
# What we DON'T need from v2.4.0:
# CONFIG_BT_PERIPHERAL=y           # No connections
# CONFIG_BT_SMP=y                  # No security needed  
# CONFIG_BT_BONDABLE=y             # No bonding
# CONFIG_BT_SETTINGS=y             # No persistent connections
# CONFIG_BT_L2CAP_TX_MTU=498       # No L2CAP layer
# CONFIG_BT_CONN_TX_MAX=64         # No connections
# CONFIG_CJSON_LIB=y               # No JSON config needed

# What we DO need (minimal):
CONFIG_BT=y                        # Core BLE stack
CONFIG_BT_BROADCASTER=y            # Advertising only
CONFIG_BT_DEVICE_NAME="AcousticGuardian"
CONFIG_BT_CTLR_TX_PWR_PLUS_4=y     # Maximum range
CONFIG_BT_MAX_CONN=0               # Explicitly no connections
```

### 7.3 Implementation Steps

#### Day 1: Basic BLE Setup
1. **Add minimal BLE config** to existing prj.conf
2. **Initialize BLE in main()** - just `bt_enable()` call
3. **Test basic advertising** with static device name
4. **Validate with nRF Connect** - device should appear in scan

#### Day 2: Alert Integration  
1. **Create alert message queue** using existing k_msgq patterns
2. **Implement BLE alert thread** with advertising burst logic
3. **Modify threat detection** to trigger BLE alerts
4. **Test with real threats** - verify advertising data in nRF Connect

### 7.4 Testing Strategy (Simplified)

**Phase 1 Testing: BLE Initialization**
- Boot system, check for BLE init errors
- Use nRF Connect to scan for "AcousticGuardian" 
- Verify ML processing still works normally

**Phase 2 Testing: Alert Broadcasting**
- Trigger gunshot/chainsaw detection
- Check nRF Connect shows advertising data changes
- Verify 30-second burst pattern timing
- Confirm system returns to normal after alert

**Phase 3 Testing: System Integration** 
- Run continuous operation test (multiple hours)
- Measure power consumption with/without BLE
- Test multiple rapid alerts (queue handling)
- Validate range in actual deployment environment

### 7.5 Risk Assessment (Much Lower!)

**LOW RISK: BLE Broadcaster**
- Simplest BLE role, well-tested in Nordic SDK
- No complex connection state management
- Minimal memory footprint
- Easy to debug advertising issues

**LOW RISK: Configuration Compatibility**
- Basic BLE configs are identical v2.4.0 → v2.9.2
- No advanced features that might have changed
- Broadcaster role is most stable BLE functionality

**LOW RISK: Integration Impact**  
- No changes to existing ML processing threads
- BLE alert thread runs independently
- Queue-based communication (proven pattern)
- Easy to disable BLE if issues arise

## 8. Risk Assessment

### High Risk
- **BLE Stack Integration**: Complex integration with existing threads
  - *Mitigation*: Careful thread priority management and testing
- **Power Consumption**: BLE could impact battery life significantly
  - *Mitigation*: Precise timing control and power measurements

### Medium Risk
- **Memory Constraints**: nRF5340 has limited RAM for BLE stack
  - *Mitigation*: Minimal BLE configuration, no connections
- **Forest Environment**: RF propagation challenges
  - *Mitigation*: Maximum TX power, burst transmission pattern

### Low Risk
- **Nordic SDK Compatibility**: v2.9.2 has stable BLE support
- **Existing Code Impact**: Minimal changes to working system

## 9. Success Criteria

### Technical Success
- [ ] BLE alerts transmitted within 200ms of threat detection
- [ ] Alert reception range ≥ 100m in forest environment
- [ ] Power consumption increase ≤ 10%
- [ ] No impact on existing ML processing performance
- [ ] 95%+ alert delivery success rate

### Functional Success
- [ ] Gunshot alerts include correct threat type and confidence
- [ ] Chainsaw alerts include correct threat type and confidence
- [ ] Multiple receivers can simultaneously receive alerts
- [ ] Alert deduplication prevents spam
- [ ] System maintains 24+ hour battery life

### User Experience Success
- [ ] Smartphone app receives and displays alerts immediately
- [ ] Alert information is clear and actionable
- [ ] No false positive alerts from system malfunctions
- [ ] Simple deployment process (no complex configuration)

This design provides a clear roadmap for implementing BLE alert transmission while maintaining the reliability and performance of your existing Acoustic Guardian system.

## 10. Simplified Implementation Roadmap

### Day 1: BLE Foundation
**Morning: Configuration Setup**
```bash
# Add to existing prj.conf:
CONFIG_BT=y
CONFIG_BT_BROADCASTER=y  
CONFIG_BT_DEVICE_NAME="AcousticGuardian"
CONFIG_BT_CTLR_TX_PWR_PLUS_4=y
CONFIG_BT_MAX_CONN=0

# Test compilation:
west build -p always -b thingy53_nrf5340_cpuapp
```

**Afternoon: Basic BLE Initialization**
```c
// Add to main.cpp:
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gap.h>

// In main() function:
int rc = bt_enable(NULL);
if (rc) {
    LOG_ERR("BLE init failed: %d", rc);
} else {
    LOG_INF("✅ BLE initialized successfully");
}

// Test: Device should appear in nRF Connect as "AcousticGuardian"
```

### Day 2: Alert System Implementation
**Morning: Message Queue & Thread**  
```c
// Alert data structure
struct threat_alert_msg {
    uint8_t threat_type;     // 1=gunshot, 2=chainsaw
    uint8_t confidence;      // 0-100%
    uint32_t timestamp;      // Unix timestamp
};

// Message queue
K_MSGQ_DEFINE(threat_alert_queue, sizeof(struct threat_alert_msg), 10, 4);

// BLE alert thread
void ble_alert_thread(void *p1, void *p2, void *p3) {
    struct threat_alert_msg alert;
    while (1) {
        k_msgq_get(&threat_alert_queue, &alert, K_FOREVER);
        // Start advertising with alert data
        start_threat_advertising(&alert);
        k_sleep(K_SECONDS(30));  // 30-second burst
        bt_le_adv_stop();
    }
}
```

**Afternoon: Threat Detection Integration**
```c  
// Modify process_threat_detection() function:
if (gunshot_confidence > GUNSHOT_THRESHOLD) {
    // Existing LED logic...
    
    // NEW: Send BLE alert
    struct threat_alert_msg alert = {
        .threat_type = 1,  // gunshot
        .confidence = (uint8_t)(gunshot_confidence * 100),
        .timestamp = k_uptime_get_32()
    };
    k_msgq_put(&threat_alert_queue, &alert, K_NO_WAIT);
}
```

### Testing Validation

**Day 1 Success Criteria:**
- [x] System boots without BLE errors
- [x] Device "AcousticGuardian" visible in nRF Connect app
- [x] ML processing continues normally (no performance impact)
- [x] Power consumption increase ≤ 2mA (BLE idle state)

**Day 2 Success Criteria:**  
- [x] Gunshot detection triggers BLE advertising
- [x] Chainsaw detection triggers BLE advertising
- [x] Alert data visible in nRF Connect manufacturer data
- [x] 30-second advertising burst pattern works
- [x] System returns to normal operation after alert

**Testing with nRF Connect App:**
```
1. Open nRF Connect mobile app
2. Start BLE scanning
3. Trigger threat on Acoustic Guardian (play audio)
4. Watch for "AcousticGuardian" to appear/update in scan list
5. Tap device → Raw Data → Manufacturer Data
6. Verify alert data:
   - Byte 0: 0xAG (signature) 
   - Byte 1: threat type (01=gunshot, 02=chainsaw)
   - Byte 2: confidence level (0-100)
   - Bytes 3-6: timestamp
```

### Next Steps (Future Enhancements)
**Week 2: Mobile App Development**
- Simple Android/iOS app to parse advertising data
- Real-time threat alert notifications  
- Basic threat history display
- Multiple device monitoring

**Week 3: Field Deployment**
- Range testing in forest environment
- Power consumption optimization
- Multiple device coordination
- Production deployment validation

This simplified approach gets you **immediate results** with **minimal risk** and can be implemented in just **2 days** instead of weeks. The BLE advertising approach is perfect for testing with the nRF Connect app and provides a solid foundation for future mobile app development.