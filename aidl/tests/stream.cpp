// Exercise the Android worker and queue code on Linux. Only descriptor types
// are simulated. The client keeps the original status mapping across reopen.
#include "Stream.h"
#include <cassert>
#include <cstdio>
#include <sys/stat.h>
#include <utility>

namespace {
struct Fd {
    int fd;
    explicit Fd(int value) : fd(value) {}
    Fd(Fd &&other) : fd(std::exchange(other.fd, -1)) {}
    ~Fd() { if (fd >= 0) close(fd); }
    Fd dup() const { return Fd(::dup(fd)); }
    int get() const { return fd; }
};

struct Descriptor {
    struct Grant { int fd, offset; int64_t extent; };
    struct { std::vector<Fd> fds; } handle;
    std::vector<Grant> grantors;
    int flags, quantum;
};

struct Api {
    struct Status { int32_t code, consumed, produced; };
    struct OpenEffectReturn { Descriptor statusMQ, inputDataMQ, outputDataMQ; };
};

struct Mapping {
    uint8_t *base;
    struct stat info;
    explicit Mapping(const Descriptor &d) {
        const int fd = d.handle.fds.at(0).get();
        assert(fstat(fd, &info) == 0);
        base = static_cast<uint8_t *>(mmap(nullptr, info.st_size, PROT_READ | PROT_WRITE,
                                           MAP_SHARED, fd, 0));
        assert(base != MAP_FAILED);
    }
    ~Mapping() { munmap(base, info.st_size); }
    std::atomic<uint64_t> &counter(size_t offset) {
        return *reinterpret_cast<std::atomic<uint64_t> *>(base + offset);
    }
};
} // namespace

int main() {
    Engine engine;
    engine.running = true;
    engine.dsp.SetSamplingRate(48000);
    engine.dsp.ResetAllEffects();
    AudioStream<Api> stream;
    Api::OpenEffectReturn initial;
    assert(stream.start(engine, 384, initial));
    Mapping status(initial.statusMQ);
    assert(initial.statusMQ.quantum == sizeof(Api::Status));
    auto &events = *reinterpret_cast<std::atomic<uint32_t> *>(
        status.base + initial.statusMQ.grantors.at(3).offset);
    initial.statusMQ.handle.fds.clear(); // Binder released its copy after the reply.
    uint64_t frames = 0;
    for (unsigned i = 0; i < 64; ++i) {
        const size_t count = i % 2 ? 960 : 384;
        Api::OpenEffectReturn resized;
        if (i) {
            stream.requestReopen();
            assert(events.fetch_and(~1024u) & 1024);
            assert(stream.reopen(engine, count, resized));
            Mapping returned(resized.statusMQ);
            assert(returned.info.st_ino == status.info.st_ino);
            assert(returned.info.st_dev == status.info.st_dev);
            assert(resized.statusMQ.quantum == sizeof(Api::Status));
        }
        auto &q = i ? resized : initial;
        Mapping input(q.inputDataMQ), output(q.outputDataMQ);
        const size_t bytes = count * sizeof(float);
        assert(q.inputDataMQ.grantors.at(2).extent == int64_t(bytes));
        std::fill_n(reinterpret_cast<float *>(input.base + 16), count, 0.125f);
        input.counter(8).store(bytes);
        events.fetch_or(2048);
        syscall(SYS_futex, &events, FUTEX_WAKE_BITSET, 1, nullptr, nullptr, 2048);
        while (true) {
            auto prior = events.fetch_and(~2u);
            if (prior & 2) break;
            syscall(SYS_futex, &events, FUTEX_WAIT_BITSET, prior, nullptr, nullptr, 2);
        }
        assert(status.counter(8).load() == (i + 1) * sizeof(Api::Status));
        Api::Status reply;
        std::memcpy(&reply, status.base + 16, sizeof(reply));
        assert(reply.code == 0 && reply.consumed == int(count) && reply.produced == int(count));
        assert(input.counter(0).load() == bytes && output.counter(8).load() == bytes);
        // Initial limiter delay is 256 frames. A reset on reopen would insert more zeros.
        auto *samples = reinterpret_cast<float *>(output.base + 16);
        for (size_t j = 0; j < count; ++j)
            assert(samples[j] == (frames + j / 2 < 256 ? 0.0f : 0.125f));
        output.counter(0).store(bytes);
        status.counter(0).fetch_add(sizeof(reply));
        frames += count / 2;
    }
    std::lock_guard lock(engine.guard);
    assert(engine.dsp.GetProcessedFrames() == frames);
    puts("PASS - 63 reopens with the original status queue and continuous audio");
}
