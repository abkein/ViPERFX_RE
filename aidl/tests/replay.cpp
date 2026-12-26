// Exercise the real Control.cpp, ViperContext decoder and ViPERDSP.
// Only Binder types and Android logging are simulated. No service is registered.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "Control.cpp"
using BytesIn = std::vector<uint8_t>;

// Simulate discovery before the service manager accepts the registration.
static int attempts;
extern "C" binder_status_t AServiceManager_addService(AIBinder *binder, const char *name) {
    assert(binder && !std::strcmp(name, "viper.control"));
    return ++attempts == 1 ? -1 : STATUS_OK;
}

template<typename T>
static void put(BytesIn& b, size_t off, T value) {
    assert(off+sizeof(T) <= b.size());
    std::memcpy(b.data()+off, &value, sizeof(T));
}

static BytesIn snapshot(bool custom) {
    // The application sends a 12-byte typed header plus a packed Kotlin snapshot.
    const uint32_t size = custom ? 1276 : 1156;
    BytesIn b(12+size,0);
    put(b,0,5u);
    put(b,4,-1);
    put(b,8,size);
    put(b,12,1.f);
    put(b,16,1.f);
    constexpr size_t eq = 12+868;
    put(b,eq,uint8_t(1));
    put(b,eq+4,1u);
    put(b,eq+8,6000.f);
    put(b,eq+12,1.2f);
    put(b,eq+16,-6.f);
    put(b,eq+20,-30.f);
    put(b,eq+24,2.f);
    put(b,eq+28,20.f);
    if (custom) {
        put(b,eq+288,2);
        put(b,eq+292,9000);
        put(b,eq+296,15000);
    }
    return b;
}

static BytesIn edit(int value, int index = 0) {
    BytesIn b(16);
    put(b,0,2u);
    put(b,4,index);
    put(b,8,1u);
    put(b,12,value);
    return b;
}

static void check(const Engine& e,int mode,int low,int high) {
    const auto& p=e.dsp.CurrentParams();
    assert(p.master_limiter.left_gain==1 && p.master_limiter.right_gain==1);
    const auto& eq=p.dynamic_eq;
    assert(eq.enable && eq.band_count==1 && eq.bands[0].frequency==6000 && eq.bands[0].gain==-6);
    const auto& detector=eq.detectors[0];
    assert(detector.mode==mode && detector.low_hz==low && detector.high_hz==high);
}

// Measure the entire processing chain after dispatching an APK-format snapshot.
// Each 80 ms measurement window spans whole probe periods, after limiter lookahead.
static double measure(Engine& e, double trigger, double probe) {
    constexpr int rate = 48000, frames = 192;
    constexpr double amp = 0.008, phase = 2 * 3.141592653589793 / rate;
    e.dsp.SetSamplingRate(rate);
    e.dsp.ResetAllEffects();
    double during = 0, after = 0;
    std::vector<float> x(2*frames);
    for (int base=0; base<rate; base+=frames) {
        for (int i=0; i<frames; ++i) {
            const int n = base+i;
            x[2*i] = n>=9600 && n<19200 ? 0.25*std::sin(phase*n*trigger) : 0;
            x[2*i+1] = amp*std::sin(phase*n*probe);
        }
        e.dsp.Process(x, frames);
        for (int i=0; i<frames; ++i) {
            const int n = base+i;
            const double power = double(x[2*i+1])*x[2*i+1];
            if (n>=14400 && n<18240) during += power;
            if (n>=33600 && n<37440) after += power;
        }
    }
    auto db = [=](double p){return 10*std::log10(2*p/(3840*amp*amp));};
    std::printf("Full DSP: %.0f Hz burst, %.0f Hz probe, %.3f dB during, %.3f dB after\n",
                trigger,probe,db(during),db(after));
    assert(std::abs(db(after))<0.015);
    return db(during);
}

int main() {
    using namespace viper::params;
    assert(!registerControl() && attempts == 1);
    assert(registerControl() && attempts == 2);
    assert(registerControl() && attempts == 2);
    puts("PASS - publication retries on failure and stops on success");
    Control ctrl;
    aidl::viper::fx::BnViperControl &api=ctrl;
    auto send=[&](int id, const BytesIn &v){ return api.dispatchParam(id,v).code==0; };
    auto full = snapshot(true);
    assert(send(kParamSetFullParams,full));
    Engine first;
    attachEngine(&first);
    first.dsp.SetSamplingRate(48000);
    first.dsp.ResetAllEffects();
    check(first,2,9000,15000);
    assert(send(kParamDynamicEqBandDetectorMode,edit(1)));
    assert(send(kParamDynamicEqBandDetectorLowHz,edit(8300)));
    assert(send(kParamDynamicEqBandDetectorHighHz,edit(14600)));
    assert(send(kParamDynamicEqBandDetectorMode,edit(2)));
    check(first,2,8300,14600);
    Engine second;
    attachEngine(&second);
    check(second,2,8300,14600);
    std::optional<aidl::viper::fx::BnViperControl::DriverStatus> status;
    first.running=true;
    std::vector<float> audio(256,0.0f);
    first.dsp.Process(audio,128);
    assert(!api.getStatus(&status).code && status->enabled && status->processedFrames==128);
    assert(status->sampleRate==48000);
    assert(send(kParamSetFullParams,snapshot(false)));
    check(first,0,9000,15000);
    check(second,0,9000,15000);
    detachEngine(&first);
    detachEngine(&second);
    full.pop_back();
    assert(!send(kParamSetFullParams,full));
    assert(!send(kParamDynamicEqBandDetectorMode,edit(7)));
    assert(!send(kParamDynamicEqBandDetectorLowHz,edit(9000,10)));
    Engine third;
    attachEngine(&third);
    check(third,0,9000,15000);
    assert(send(kParamSetFullParams,snapshot(true)));
    check(third,2,9000,15000);
    assert(std::abs(measure(third,120,6000))<0.015);
    assert(std::abs(measure(third,12000,6000)+6)<0.2);
    assert(std::abs(measure(third,12000,14000))<1.5);
    assert(send(kParamSetFullParams,snapshot(false)));
    assert(std::abs(measure(third,120,6000)+6)<0.2);
    detachEngine(&third);
    puts("PASS - app wire layout, live detector edits, status, replay and Broadband restoration");
}
