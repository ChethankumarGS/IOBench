// IOBench - storage & caching workload profiler
// Measures sequential vs random read/write IOPS and p99 latency on Linux,
// and compares a lock-free SPSC ring-buffer batched writer against direct writes.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <string>
#include <vector>
#include <algorithm>
#include <atomic>
#include <unistd.h>
#include <sys/stat.h>

using Clock = std::chrono::steady_clock;
static const size_t BLOCK = 4096;

struct Result {
    std::string mode;
    long ops = 0;
    double seconds = 0.0;
    double p99_us = 0.0;
    std::vector<double> lat_us;
};

static double now_us(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::micro>(b - a).count();
}

static void fill(char* buf, size_t n, unsigned seed) {
    unsigned x = seed ? seed : 1;
    for (size_t i = 0; i < n; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; buf[i] = (char)x; }
}

Result run_writes(const std::string& path, const std::string& mode, long blocks, bool random) {
    int fd = open(path.c_str(), O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (fd < 0) { perror("open"); exit(1); }
    char* buf; posix_memalign((void**)&buf, BLOCK, BLOCK);
    fill(buf, BLOCK, 42);
    Result r; r.mode = mode;
    auto t0 = Clock::now();
    for (long i = 0; i < blocks; i++) {
        off_t off = random ? (off_t)(rand() % blocks) * BLOCK : (off_t)i * BLOCK;
        auto a = Clock::now();
        if (pwrite(fd, buf, BLOCK, off) != (ssize_t)BLOCK) { perror("pwrite"); exit(1); }
        auto b = Clock::now();
        r.lat_us.push_back(now_us(a, b));
    }
    fsync(fd);
    auto t1 = Clock::now();
    r.ops = blocks; r.seconds = std::chrono::duration<double>(t1 - t0).count();
    close(fd); free(buf);
    return r;
}

Result run_reads(const std::string& path, const std::string& mode, long blocks, bool random) {
    int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) { perror("open"); exit(1); }
    char* buf; posix_memalign((void**)&buf, BLOCK, BLOCK);
    Result r; r.mode = mode;
    auto t0 = Clock::now();
    for (long i = 0; i < blocks; i++) {
        off_t off = random ? (off_t)(rand() % blocks) * BLOCK : (off_t)i * BLOCK;
        auto a = Clock::now();
        if (pread(fd, buf, BLOCK, off) != (ssize_t)BLOCK) { perror("pread"); exit(1); }
        auto b = Clock::now();
        r.lat_us.push_back(now_us(a, b));
    }
    auto t1 = Clock::now();
    r.ops = blocks; r.seconds = std::chrono::duration<double>(t1 - t0).count();
    close(fd); free(buf);
    return r;
}

// --- lock-free SPSC ring buffer: producer builds blocks, consumer thread writes ---
template <size_t N>
class Ring {
    struct Slot { char data[BLOCK]; };
    Slot slots[N];
    std::atomic<size_t> head{0}, tail{0};
public:
    bool push(const char* d) {
        size_t h = head.load(std::memory_order_relaxed);
        size_t n = (h + 1) % N;
        if (n == tail.load(std::memory_order_acquire)) return false;
        memcpy(slots[h].data, d, BLOCK);
        head.store(n, std::memory_order_release);
        return true;
    }
    bool pop(char* d) {
        size_t t = tail.load(std::memory_order_relaxed);
        if (t == head.load(std::memory_order_acquire)) return false;
        memcpy(d, slots[t].data, BLOCK);
        tail.store((t + 1) % N, std::memory_order_release);
        return true;
    }
};

struct BatchCtx { int fd; long blocks; Ring<1024>* ring; std::atomic<bool>* done; };

static void* batch_writer(void* arg) {
    BatchCtx* c = (BatchCtx*)arg;
    char* buf; posix_memalign((void**)&buf, BLOCK, BLOCK);
    long i = 0;
    while (i < c->blocks) {
        if (c->ring->pop(buf)) {
            if (write(c->fd, buf, BLOCK) != (ssize_t)BLOCK) { perror("write"); exit(1); }
            i++;
        } else if (c->done->load(std::memory_order_acquire) && i >= c->blocks) break;
    }
    free(buf);
    return nullptr;
}

Result run_batched(const std::string& path, long blocks) {
    int fd = open(path.c_str(), O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (fd < 0) { perror("open"); exit(1); }
    Ring<1024> ring; std::atomic<bool> done{false};
    BatchCtx ctx{fd, blocks, &ring, &done};
    pthread_t th; pthread_create(&th, nullptr, batch_writer, &ctx);
    char* buf; posix_memalign((void**)&buf, BLOCK, BLOCK);
    fill(buf, BLOCK, 7);
    Result r; r.mode = "seq_write_ringbuf";
    auto t0 = Clock::now();
    for (long i = 0; i < blocks; i++) while (!ring.push(buf)) {}
    done.store(true, std::memory_order_release);
    pthread_join(th, nullptr);
    fsync(fd);
    auto t1 = Clock::now();
    r.ops = blocks; r.seconds = std::chrono::duration<double>(t1 - t0).count();
    close(fd); free(buf);
    return r;
}

static double p99(std::vector<double>& v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[(size_t)(v.size() * 0.99) - 1];
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp";
    long blocks = argc > 2 ? atol(argv[2]) : 16384; // 64 MiB at 4K
    std::string f = dir + "/iobench_data.bin";
    printf("mode,iops,p99_us,mb_per_s\n");
    std::vector<Result> rs;
    rs.push_back(run_writes(f, "seq_write", blocks, false));
    rs.push_back(run_batched(f, blocks));
    rs.push_back(run_reads(f, "seq_read", blocks, false));
    rs.push_back(run_reads(f, "rand_read", blocks, true));
    rs.push_back(run_writes(f, "rand_write", blocks, true));
    for (auto& r : rs) {
        double iops = r.ops / r.seconds;
        double mbs = iops * BLOCK / 1e6;
        printf("%s,%.0f,%.1f,%.1f\n", r.mode.c_str(), iops,
               r.lat_us.empty() ? 0.0 : p99(r.lat_us), mbs);
    }
    unlink(f.c_str());
    return 0;
}
