# Acoustic Guardian - Firmware Changelog

## [v1.0] - 2025-02-17

### Added
- Reduced console logging to show only threat detection alerts (chainsaw, gunshot, unknown)
- Clean startup sequence with minimal noise for better log readability

### Completed Tasks
- ✅ **Logging Cleanup**: Removed 197 lines of verbose logging from initial firmware  
- ✅ **Threat Alert Focus**: Configured system to display only relevant threat detection output
- ✅ **Git Backup**: Tagged stable version as `v1.0-working-model` for safe rollback

### Investigation Notes: Model v11 Integration Attempt

**Objective**: Upgrade from Edge Impulse v1.0 model to v11 model for improved accuracy

**Approach Tested**:
1. Extract v11 complete export (includes SDK and model files)
2. Replace model files (model-parameters/, tflite-model/) with v11 versions
3. Disable YOLO template compilation (since classification doesn't need detection code)

**Challenges Encountered**:

1. **YOLO Template Compilation Error** ❌ (RESOLVED)
   - Issue: Even with model configured for classification, YOLO post-processing templates were instantiating
   - Root Cause: `#ifdef EI_HAS_YOLO_PRO` checks with `#define X 0` still evaluate to true in C preprocessor
   - Solution: Changed `#if EI_HAS_YOLO_PRO` to `#if 0` in `ei_postprocessing_common.h` (lines 2002, 2171)
   - Status: ✅ Successfully prevented YOLO template compilation

2. **Hardware Driver Incompatibility** ❌ (UNRESOLVED)
   - Issue: PDM microphone driver errors with v11 SDK (`nrfx_pdm_0_irq_handler` not declared)
   - Root Cause: v11 SDK includes incompatible nrfx PDM headers vs nRF Connect SDK v2.9.2
   - The issue persists even when:
     - Using v1.0 SDK with v11 model files
     - Using v11 complete SDK export
     - Using both v1.0 and v11 microphone driver code
   - Status: ❌ Cannot be resolved without upgrading nRF Connect SDK version (outside project scope)

### Architecture Decision

**Problem**: v11 model export bundled with its own SDK which has PDM driver incompatibilities with nRF Connect v2.9.2

**Decision**: Maintain v1.0-working-model as production version
- ✅ Hardware (microphone) fully functional and tested
- ✅ Logging reduced and optimized  
- ⏳ v11 model integration requires nRF SDK version upgrade (complex, risky change)
- ✅ v1.0 model acceptable for current threat detection (chainsaw, gunshot classification)

### Technical Details for Future Reference

**Files Modified During Investigation**:
- `edge-impulse-sdk/classifier/postprocessing/ei_postprocessing_common.h` - Disabled YOLO templates
- `model-parameters/model_metadata.h` - Attempted to remove detection flags
- Various test configurations with v11 model files

**Backup Files Created**:
- `backup_20260127_154041/` - Complete v1.0 working state backup
- `model-parameters_v1.0-backup/` - Original v1.0 model files
- `tflite-model_v1.0-backup/` - Original v1.0 model binary
- `edge-impulse-sdk-v11-temp/` - v11 SDK export for reference

**Key Findings**:
- Edge Impulse v11 export is self-contained but incompatible with nRF SDK v2.9.2
- YOLO template inclusion issue can be fixed with preprocessing conditionals
- True blocker is nRF hardware driver API changes between SDK versions
- Hybrid approach (v1.0 SDK + v11 model) doesn't work due to driver-level incompatibilities

### Recommendations for Future Upgrades

To successfully integrate Edge Impulse v11 model:
1. Upgrade nRF Connect SDK to version compatible with nRFx v11 drivers
2. Or: Request Edge Impulse export targeting nRF SDK v2.9.2 specifically
3. Test driver APIs in new SDK thoroughly before model integration

### Test Status
- ✅ v1.0 builds successfully
- ✅ Deployment to Nordic Thingy53 confirmed working
- ✅ Threat detection functioning (chainsaw, gunshot, unknown classification)
- ⏳ v11 model: Investigation complete, integration not feasible without SDK upgrade

---

**Current Build**: v1.0-working-model (tag: v1.0-working-model)  
**Hardware**: Nordic Thingy53 nRF5340  
**SDK**: nRF Connect SDK v2.9.2  
**Build System**: west/cmake/ninja
