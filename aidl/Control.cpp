#include "Control.h"
#include "Layout.inc"
#include "viper/constants.h"
#include <aidl/viper/fx/BnViperControl.h>
#include <dlfcn.h>
#include <algorithm>
#include <optional>
#include <android/log.h>

// Platform symbol exported by libbinder_ndk on the device, absent from NDK stubs.
extern "C" binder_status_t AServiceManager_addService(AIBinder *, const char *)
    __attribute__((weak, visibility("default")));

bool DecodeParamValue(const uint8_t *, size_t, viper::ParamValue *);

namespace {
using namespace viper::params;
using ndk::ScopedAStatus;
using Bytes = std::vector<uint8_t>;
std::mutex registry;
std::vector<Engine *> engines;
// Keep the last full states and edits so new Android audio sessions inherit them.
struct Edit {
    int id;
    int index;
    Bytes bytes;
};
std::vector<Edit> edits;
std::vector<Edit> kernel;
size_t kernelBytes = 0;

bool decode(const Bytes &bytes, viper::ParamValue &value) {
    return DecodeParamValue(bytes.data(), bytes.size(), &value) &&
           value.float_count <= bytes.size()/4 && value.int_count <= bytes.size()/4;
}

class Control final : public aidl::viper::fx::BnViperControl {
    ScopedAStatus dispatchParam(int32_t id, const Bytes &bytes) override {
        viper::ParamValue v;
        if (!decode(bytes, v) || v.index < -1 || v.index > 128 ||
            id < kParamResetAllEffects || id > 0x103ff) {
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        }
        // Validate snapshots before caching, even if the first engine is not attached yet.
        // ViPER::DispatchParamValue handles the missing master gains in both APK layouts.
        if (id == kParamSetFullParams &&
            (v.type != viper::ParamValueType::kBytes || v.index != -1 ||
             (v.byte_count != kAppSnapshotSize && v.byte_count != kAppLegacySize))) {
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        }
        if (id >= kParamDynamicEqBandFrequency && id <= kParamDynamicEqBandDetectorHighHz &&
            (v.index < 0 || v.index >= 10))
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        if (id >= kParamDynamicEqBandDetectorMode && id <= kParamDynamicEqBandDetectorHighHz &&
            (v.type != viper::ParamValueType::kInt ||
             (id == kParamDynamicEqBandDetectorMode ? (v.int_value < 0 || v.int_value > 2)
                                                    : (v.int_value < 20 || v.int_value > 20000))))
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        std::lock_guard lock(registry);
        const bool bulk = id >= kParamConvolverPrepareBuffer && id <= kParamConvolverCommitBuffer;
        if (bulk && id != kParamConvolverPrepareBuffer && kernelBytes + bytes.size() > 64*1024*1024)
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        for (auto *e : engines) {
            std::lock_guard audio(e->guard);
            if (!e->dsp.DispatchParamValue(id, v))
                return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        }
        if (bulk) {
            if (id == kParamConvolverPrepareBuffer) {
                kernel.clear();
                kernelBytes = 0;
            }
            kernel.push_back({id, v.index, bytes});
            kernelBytes += bytes.size();
        } else if (id != kParamResetAllEffects) {
            std::erase_if(edits, [&](const Edit &old) {
                if (id == kParamSetFullParams) return old.id != kParamDdcCoefficients;
                return old.id == id && old.index == v.index;
            });
            if (edits.size() < 512) edits.push_back({id, v.index, bytes});
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus getStatus(std::optional<DriverStatus> *out) override {
        std::lock_guard lock(registry);
        auto *status = &out->emplace();
        status->versionCode = VERSION_CODE;
        status->versionName = VERSION_NAME;
        status->arch = VIPER_ARCHITECTURE;
        for (auto *e : engines) {
            std::lock_guard audio(e->guard);
            if (e->running || !status->enabled) {
                status->enabled = e->running;
                status->sampleRate = e->dsp.GetSamplingRate();
                status->kernelId = e->dsp.GetConvolverKernelID();
            }
            status->processedFrames += e->dsp.GetProcessedFrames();
        }
        return ScopedAStatus::ok();
    }
};
} // namespace

bool registerControl() {
    // viper.control is an app control service. Only the HAL IEffect binder
    // uses VINTF stability. A failed publication must be retried on create.
    static std::mutex registration;
    static bool registered = false;
    std::lock_guard lock(registration);
    if (registered) return true;

    static auto control = ndk::SharedRefBase::make<Control>();
    static auto binder = control->asBinder();
    auto lookup = reinterpret_cast<decltype(&AServiceManager_addService)>(
        dlsym(RTLD_DEFAULT, "AServiceManager_addService"));
    auto add = AServiceManager_addService ? AServiceManager_addService : lookup;
    if (!add || !binder.get()) {
        __android_log_print(ANDROID_LOG_ERROR, "ViPER", "Ctrl: missing %s",
                            add ? "control binder" : "AServiceManager_addService");
        return false;
    }
    const auto rc = add(binder.get(), "viper.control");
    registered = rc == STATUS_OK;
    __android_log_print(registered ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "ViPER",
                        "Ctrl: %s addService viper.control -> %d (weak=%d lookup=%d)",
                        VERSION_NAME, int(rc), AServiceManager_addService != nullptr,
                        lookup != nullptr);
    return registered;
}

void attachEngine(Engine *engine) {
    std::lock_guard lock(registry);
    for (const auto *list : {&edits, &kernel}) {
        for (const auto &edit : *list) {
            viper::ParamValue value;
            if (decode(edit.bytes, value)) engine->dsp.DispatchParamValue(edit.id, value);
        }
    }
    engines.push_back(engine);
}

void detachEngine(Engine *engine) {
    std::lock_guard lock(registry);
    std::erase(engines, engine);
}
