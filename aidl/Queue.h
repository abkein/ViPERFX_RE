#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <climits>
#include <fcntl.h>
#include <new>
#include <linux/futex.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <android/log.h>
#include <dlfcn.h>
#endif

// Synchronized AIDL FMQ: byte counters, data ring, optional event word.
// AudioFlinger and the effect share the event word on the status queue.
template <typename T>
class Queue {
    using Counter = std::atomic<uint64_t>;
    using Word = std::atomic<uint32_t>;
    static_assert(Counter::is_always_lock_free && Word::is_always_lock_free);
    uint8_t *base = nullptr;
    size_t capacity = 0, mapped = 0;
    Counter *reader = nullptr, *writer = nullptr;
    Word *event = nullptr;

    void transfer(uint64_t pos, void *buffer, size_t bytes, bool writing) {
        size_t start = pos % capacity;
        size_t first = std::min(bytes, capacity - start);
        auto *data = base + 16;
        auto *p = static_cast<uint8_t *>(buffer);
        if (writing) {
            std::memcpy(data + start, p, first);
            std::memcpy(data, p + first, bytes - first);
        } else {
            std::memcpy(p, data + start, first);
            std::memcpy(p + first, data, bytes - first);
        }
    }

public:
    Queue() = default;
    Queue(const Queue &) = delete;
    ~Queue() { if (base) munmap(base, mapped); }

    template <class Descriptor>
    bool create(Descriptor &desc, size_t count, bool withEvent = false) {
        capacity = count * sizeof(T);
        size_t offset = (16 + capacity + 7) & ~size_t(7);
        mapped = offset + (withEvent ? 4 : 0);
#ifdef __ANDROID__
        // Follow Android's FMQ allocator, including page alignment and protection.
        // libcutils is provided by the HAL platform, outside the public NDK.
        static void *const utils = dlopen("libcutils.so", RTLD_NOW | RTLD_LOCAL);
        static auto createRegion = utils ? reinterpret_cast<int (*)(const char *, size_t)>(
            dlsym(utils, "ashmem_create_region")) : nullptr;
        static auto setProt = utils ? reinterpret_cast<int (*)(int, int)>(
            dlsym(utils, "ashmem_set_prot_region")) : nullptr;
        if (!createRegion || !setProt) {
            __android_log_print(ANDROID_LOG_ERROR, "ViPER", "FMQ: missing ashmem API");
            return false;
        }
        const size_t page = getpagesize();
        mapped = (mapped + page - 1) & ~(page - 1);
        int fd = createRegion("MessageQueue", mapped);
        if (fd < 0) {
            __android_log_print(ANDROID_LOG_ERROR, "ViPER", "FMQ: create: %s", strerror(errno));
            return false;
        }
        desc.handle.fds.emplace_back(fd);
        if (setProt(fd, PROT_READ | PROT_WRITE) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, "ViPER", "FMQ: setProt: %s", strerror(errno));
            return false;
        }
#else
        int fd = memfd_create("Lipton4FX", MFD_CLOEXEC | MFD_ALLOW_SEALING);
        if (fd < 0) return false;
        desc.handle.fds.emplace_back(fd);
        if (ftruncate(fd, mapped) != 0 || fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW) < 0)
            return false;
#endif
        void *ptr = mmap(nullptr, mapped, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (ptr == MAP_FAILED) {
#ifdef __ANDROID__
            __android_log_print(ANDROID_LOG_ERROR, "ViPER", "FMQ: mmap: %s", strerror(errno));
#endif
            return false;
        }
        base = static_cast<uint8_t *>(ptr);
        reader = new (base) Counter(0);
        writer = new (base + 8) Counter(0);
        desc.quantum = sizeof(T);
        desc.flags = 1;
        desc.grantors = {{0, 0, 8}, {0, 8, 8}, {0, 16, int64_t(capacity)}};
        if (withEvent) {
            event = new (base + offset) Word(0);
            desc.grantors.push_back({0, int32_t(offset), 4});
        }
        return true;
    }

    size_t read(T *dst, size_t limit) {
        uint64_t pos = reader->load();
        uint64_t bytes = writer->load() - pos;
        if (!bytes || bytes > capacity || bytes % sizeof(T) || bytes > limit*sizeof(T)) return 0;
        transfer(pos, dst, bytes, false);
        reader->store(pos + bytes);
        return bytes/sizeof(T);
    }

    bool write(T *src, size_t count) {
        uint64_t pos = writer->load();
        size_t bytes = count*sizeof(T);
        if (bytes > capacity || pos - reader->load() > capacity - bytes) return false;
        transfer(pos, src, bytes, true);
        writer->store(pos + bytes);
        return true;
    }

    void signal(uint32_t mask) {
        event->fetch_or(mask);
        syscall(SYS_futex, event, FUTEX_WAKE_BITSET, INT_MAX, nullptr, nullptr, mask);
    }

    void wait(uint32_t mask) {
        for (;;) {
            uint32_t previous = event->fetch_and(~mask);
            if (previous & mask) return;
            syscall(SYS_futex, event, FUTEX_WAIT_BITSET, previous, nullptr, nullptr, mask);
        }
    }
};
