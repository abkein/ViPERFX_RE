#pragma once

// Adapted from Lipton4FX-Driver's Effect.cpp (Lipton793 and Peridot Dev).
#include "Control.h"
#include "Queue.h"
#include <memory>
#include <sys/resource.h>
#include <thread>

// The framework keeps its original status FMQ and event word across IEffect::reopen.
// Only the two sample queues and the scratch buffer change with frame count.
template<class EffectApi>
class AudioStream {
    using Status = typename EffectApi::Status;
    using Queues = typename EffectApi::OpenEffectReturn;
    static constexpr uint32_t dataReady = 1u << 11;
    static constexpr uint32_t update = 1u << 10;
    static constexpr uint32_t statusReady = 2;  // FMQ_NOT_EMPTY

    struct Audio {
        Queue<float> input, output;
        std::vector<float> buffer;
    };

    Queue<Status> status;
    decltype(Queues::statusMQ) descriptor;
    std::unique_ptr<Audio> audio;
    std::atomic<bool> closing{false};
    std::thread worker;

public:
    bool reopen(Engine &engine, size_t samples, Queues &r) {
        auto fd = descriptor.handle.fds.front().dup();
        if (fd.get() < 0) {
#ifdef __ANDROID__
            __android_log_print(ANDROID_LOG_ERROR, "ViPER", "FMQ: dup: %s", strerror(errno));
#endif
            return false;
        }
        r.statusMQ.handle.fds.emplace_back(std::move(fd));
        r.statusMQ.grantors = descriptor.grantors;
        r.statusMQ.flags = descriptor.flags;
        r.statusMQ.quantum = descriptor.quantum;

        auto next = std::make_unique<Audio>();
        if (!next->input.create(r.inputDataMQ, samples) ||
            !next->output.create(r.outputDataMQ, samples)) return false;
        next->buffer.resize(samples);
        {
            std::lock_guard lock(engine.guard);
            audio.swap(next);
        }
        return true;
    }

    bool start(Engine &engine, size_t samples, Queues &r) {
        if (!status.create(descriptor, 1, true) || !reopen(engine, samples, r)) return false;
        worker = std::thread([this, &engine] {
            pthread_setname_np(pthread_self(), "Lipton4FX");
            setpriority(PRIO_PROCESS, 0, -16);
            for (;;) {
                status.wait(dataReady);
                if (closing.load()) break;
                std::lock_guard lock(engine.guard);
                auto &buffer = audio->buffer;
                int32_t n = audio->input.read(buffer.data(), buffer.size());
                if (!n) continue;
                if (engine.running && n % 2 == 0) engine.dsp.Process(buffer, n / 2);
                bool ok = audio->output.write(buffer.data(), n);
                Status result{ok ? 0 : -EINVAL, n, ok ? n : 0};
                if (status.write(&result, 1)) status.signal(statusReady);
            }
        });
        return true;
    }

    void requestReopen() { status.signal(update); }

    ~AudioStream() {
        if (worker.joinable()) {
            closing = true;
            status.signal(dataReady);
            worker.join();
        }
    }
};
