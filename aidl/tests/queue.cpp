#include "Queue.h"
#include <cassert>
#include <thread>
#include <vector>

struct TestDescriptor {
    struct Grant { int fd, offset; int64_t extent; };
    struct { std::vector<int> fds; } handle;
    std::vector<Grant> grantors;
    int flags, quantum;
    ~TestDescriptor() { for (int fd : handle.fds) close(fd); }
};

int main() {
    TestDescriptor desc;
    Queue<float> ring;
    assert(ring.create(desc, 7, true));
    auto *mem = static_cast<uint8_t *>(mmap(nullptr, 52, PROT_READ | PROT_WRITE,
                                           MAP_SHARED, desc.handle.fds[0], 0));
    assert(mem != MAP_FAILED);
    auto &events = *reinterpret_cast<std::atomic<uint32_t> *>(mem + 48);
    auto &read = *reinterpret_cast<std::atomic<uint64_t> *>(mem);
    auto &write = *reinterpret_cast<std::atomic<uint64_t> *>(mem+8);
    auto *data = reinterpret_cast<float *>(mem+16);
    assert(desc.grantors[3].offset == 48 && desc.quantum == 4);
    std::thread effect([&] {
        for (int i = 0; i < 10000; ++i) {
            ring.wait(2048);
            float block[5];
            assert(ring.read(block, 5) == 5);
            for (float &v : block) v *= 2;
            assert(ring.write(block, 5));
            ring.signal(2);
        }
    });
    for (int i = 0; i < 10000; ++i) {
        for (int j = 0; j < 5; ++j) data[(write/4 + j)%7] = i+j;
        write += 20;
        events.fetch_or(2048);
        syscall(SYS_futex, &events, FUTEX_WAKE_BITSET, 1, nullptr, nullptr, 2048);
        while (!(events.fetch_and(~2u) & 2)) {
            syscall(SYS_futex, &events, FUTEX_WAIT_BITSET, 0, nullptr, nullptr, 2);
        }
        assert(write-read == 20);
        for (int j = 0; j < 5; ++j) assert(data[(read/4 + j)%7] == 2*(i+j));
        read += 20;
    }
    effect.join();
    munmap(mem, 52);
}
