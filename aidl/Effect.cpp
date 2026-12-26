#include "Control.h"
#include <aidl/android/hardware/audio/effect/BnEffect.h>
#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <map>
#include "Stream.h"

using namespace aidl::android::hardware::audio::effect;
using namespace aidl::android::media::audio::common;
using Result = ndk::ScopedAStatus;

extern "C" void AIBinder_markVintfStability(AIBinder *)
    __attribute__((weak, visibility("default")));

namespace {
const AudioUuid uuid{int32_t(0x90380da3), 0x8536, 0x4744, 0xa6a3, {0x57,0x31,0x97,0x0e,0x64,0x0f}};
const AudioUuid type{0x7261676f, 0x6d75, 0x7369, 0x6364, {0x28,0xe2,0xfd,0x3a,0xc3,0x9e}};

Descriptor makeDescriptor() {
    Descriptor d{};
    d.common.id.type = type;
    d.common.id.uuid = uuid;
    d.common.flags.insert = Flags::Insert::LAST;
    d.common.name = "ViPER4Android (Dynamic EQ)";
    d.common.implementor = "Lipton793, Peridot Dev, viper.WYF, Martmists, Iscle, llsl";
    return d;
}

using Stream = AudioStream<IEffect>;

class Effect final : public BnEffect {
    std::mutex guard;
    Engine engine;
    std::unique_ptr<Stream> stream;
    Parameter::Common config{};
    State state = State::INIT;
    std::map<Parameter::Tag, Parameter> settings;

    static bool valid(const Parameter::Common &cfg) {
        const auto &in = cfg.input;
        const auto &out = cfg.output;
        return in.frameCount > 0 && in.frameCount <= 65536 && out.frameCount == in.frameCount &&
               in.base == out.base && in.base.sampleRate >= 8000 && in.base.sampleRate <= 384000 &&
               in.base.format.pcm == PcmType::FLOAT_32_BIT &&
               in.base.channelMask.getTag() == AudioChannelLayout::layoutMask &&
               in.base.channelMask.get<AudioChannelLayout::layoutMask>() == 3;
    }

    Result configure(OpenEffectReturn *r) {
        stream.reset();
        {
            std::lock_guard audio(engine.guard);
            engine.dsp.SetSamplingRate(config.input.base.sampleRate);
            engine.dsp.ResetAllEffects();
        }
        auto next = std::make_unique<Stream>();
        if (!next->start(engine, config.input.frameCount * 2, *r))
            return Result::fromExceptionCode(EX_ILLEGAL_STATE);
        stream = std::move(next);
        return Result::ok();
    }

    // Platform audio HALs require a VINTF-stable IEffect binder.
    ndk::SpAIBinder createBinder() override {
        auto binder = BnEffect::createBinder();
        auto mark = AIBinder_markVintfStability;
        if (!mark) mark = reinterpret_cast<decltype(mark)>(
            dlsym(RTLD_DEFAULT, "AIBinder_markVintfStability"));
        if (mark) mark(binder.get());
        return binder;
    }

public:
    Effect() { attachEngine(&engine); }
    ~Effect() override {
        stream.reset();
        detachEngine(&engine);
        __android_log_print(ANDROID_LOG_INFO, "ViPER", "AIDL engine released");
    }

    Result getDescriptor(Descriptor *d) override {
        *d = makeDescriptor();
        return Result::ok();
    }

    Result getState(State *out) override {
        std::lock_guard lock(guard);
        *out = state;
        return Result::ok();
    }

    Result open(const Parameter::Common &c, const std::optional<Parameter::Specific> &,
                OpenEffectReturn *out) override {
        std::lock_guard lock(guard);
        if (state != State::INIT) return Result::fromExceptionCode(EX_ILLEGAL_STATE);
        if (!valid(c)) {
            __android_log_print(ANDROID_LOG_ERROR, "ViPER", "Unsupported AIDL config: %s",
                                c.toString().c_str());
            return Result::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        }
        config = c;
        auto result = configure(out);
        if (result.isOk()) state = State::IDLE;
        __android_log_print(result.isOk() ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "ViPER",
                            "AIDL open: %d Hz, %lld frames, status %d",
                            c.input.base.sampleRate, (long long)c.input.frameCount,
                            int(result.getExceptionCode()));
        return result;
    }

    Result reopen(OpenEffectReturn *out) override {
        std::lock_guard lock(guard);
        if (state == State::INIT) return Result::fromExceptionCode(EX_ILLEGAL_STATE);
        if (!stream->reopen(engine, config.input.frameCount * 2, *out))
            return Result::fromExceptionCode(EX_ILLEGAL_STATE);
        return Result::ok();
    }

    Result close() override {
        std::lock_guard lock(guard);
        stream.reset();
        std::lock_guard audio(engine.guard);
        engine.running = false;
        state = State::INIT;
        return Result::ok();
    }

    Result command(CommandId id) override {
        std::lock_guard lock(guard);
        if (!stream) return Result::fromExceptionCode(EX_ILLEGAL_STATE);
        std::lock_guard audio(engine.guard);
        if (id == CommandId::RESET) engine.dsp.ResetAllEffects();
        else if (id != CommandId::START && id != CommandId::STOP)
            return Result::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        engine.running = id == CommandId::START;
        state = engine.running ? State::PROCESSING : State::IDLE;
        return Result::ok();
    }

    Result setParameter(const Parameter &p) override {
        std::lock_guard lock(guard);
        if (p.getTag() == Parameter::common) {
            const auto &next = p.get<Parameter::common>();
            if (!valid(next)) return Result::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
            bool resize = config.input.frameCount != next.input.frameCount;
            if (config.input.base.sampleRate != next.input.base.sampleRate) {
                std::lock_guard audio(engine.guard);
                engine.dsp.SetSamplingRate(next.input.base.sampleRate);
                engine.dsp.ResetAllEffects();
            }
            config = next;
            if (resize && stream) stream->requestReopen();
        } else {
            settings.insert_or_assign(p.getTag(), p);
        }
        return Result::ok();
    }

    Result getParameter(const Parameter::Id &id, Parameter *out) override {
        std::lock_guard lock(guard);
        if (id.getTag() != Parameter::Id::commonTag)
            return Result::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        auto tag = id.get<Parameter::Id::commonTag>();
        if (tag == Parameter::common) *out = Parameter::make<Parameter::common>(config);
        else if (settings.contains(tag)) *out = settings.at(tag);
        else return Result::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        return Result::ok();
    }
};
} // namespace

#define EXPORT extern "C" __attribute__((visibility("default"))) binder_exception_t
EXPORT queryEffect(const AudioUuid *id, Descriptor *out) {
    if (!id || !out || *id != uuid) return EX_ILLEGAL_ARGUMENT;
    *out = makeDescriptor();
    registerControl();
    return EX_NONE;
}

EXPORT createEffect(const AudioUuid *id, std::shared_ptr<IEffect> *out) {
    if (!id || !out || *id != uuid) return EX_ILLEGAL_ARGUMENT;
    if (!registerControl()) return EX_ILLEGAL_STATE;
    *out = ndk::SharedRefBase::make<Effect>();
    return EX_NONE;
}

EXPORT destroyEffect(const std::shared_ptr<IEffect> &instance) {
    if (!instance) return EX_ILLEGAL_ARGUMENT;
    // The factory can pass a platform BpEffect built against a different
    // IEffect vtable. Never dispatch virtual methods on this foreign proxy.
    // The framework calls close over Binder. ~Effect also stops the worker.
    return EX_NONE;
}
