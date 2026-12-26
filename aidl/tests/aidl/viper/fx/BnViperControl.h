#pragma once
#include <string>
#include <memory>
#include <optional>
struct AIBinder {};
using binder_status_t = int;
constexpr int STATUS_OK=0, EX_ILLEGAL_ARGUMENT=3;
namespace ndk {
struct ScopedAStatus {
    int code;
    static ScopedAStatus ok() {return {0};}
    static ScopedAStatus fromExceptionCode(int v){return {v};}
};
struct SharedRefBase {
    template<class T> static std::shared_ptr<T> make() {return std::make_shared<T>();}
};
}
namespace aidl::viper::fx {
struct BnViperControl {
    struct DriverStatus {
        bool enabled=false; int sampleRate=0; long processedFrames=0;
        int kernelId=0, versionCode=0; std::string versionName, arch;
    };
    virtual ndk::ScopedAStatus dispatchParam(int32_t,const std::vector<uint8_t>&)=0;
    virtual ndk::ScopedAStatus getStatus(std::optional<DriverStatus>*)=0;
    std::shared_ptr<AIBinder> asBinder(){return std::make_shared<AIBinder>();}
    virtual ~BnViperControl() = default;
};
}
