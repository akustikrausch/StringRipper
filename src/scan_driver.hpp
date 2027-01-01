/* file scanning with a worker pool */
#pragma once

#include "scan_core.hpp"
#include "path_encoding.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <exception>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ur {

struct DriverLimits {
    uint64_t    maxBytes = 2ull * 1024 * 1024 * 1024;
    std::size_t window   = 1u * 1024 * 1024;
    std::size_t overlap  = 64u * 1024;
    unsigned    threads  = 0;
    bool        skipSystemImages = false;
    uint64_t    rangeStart = 0, rangeEnd = 0; // end is exclusive; zero means unbounded
};

/* for every pool of this process: worker count (0 = automatic) and what a worker does first */
struct PoolSetup { std::atomic<unsigned> threads{0}; void (*enter)() = nullptr; };
inline PoolSetup& poolSetup() { static PoolSetup s; return s; }

inline unsigned autoThreads() {
    const unsigned hw = std::thread::hardware_concurrency();
    return std::min(16u, hw > 3 ? hw - 2 : 1u);
}
inline unsigned chooseThreads(unsigned req) {
    if (!req) req = poolSetup().threads;
    return req ? std::min(64u, req) : autoThreads();
}

struct ScanProgress {
    std::atomic<uint64_t> total{0}, completed{0}, skipped{0};
    std::atomic<bool> planning{true}, merging{false};
    void reset() { total = 0; completed = 0; skipped = 0; planning = true; merging = false; }
    double percent() const {
        const auto n = total.load();
        if (!n) return 0.0;
        const auto processed = std::min(n, completed.load() + skipped.load());
        return 100.0 * static_cast<double>(processed) / static_cast<double>(n);
    }
};

class ScanGate {
public:
    void setPaused(bool paused) { paused_.store(paused); cv_.notify_all(); }
    bool paused() const { return paused_.load(); }
    void wait(const std::function<bool()>& cancelled) {
        if (!paused_) return;
        std::unique_lock lk(m_);
        while (paused_ && !(cancelled && cancelled())) cv_.wait_for(lk, std::chrono::milliseconds(100));
    }
private:
    std::atomic<bool> paused_{false};
    std::mutex m_;
    std::condition_variable cv_;
};

class ScanPool {
public:
    ScanPool(const Detector& det, unsigned threads, std::size_t maxInFlightBytes,
             ScanProgress* progress = nullptr, std::function<bool()> cancel = {},
             std::function<void()> pause = {})
        : det_(det), maxInFlight_(maxInFlightBytes), progress_(progress),
          cancel_(std::move(cancel)), pause_(std::move(pause)) {
        unsigned n = chooseThreads(threads);
        sinks_.resize(n);
        try {
            for (unsigned i = 0; i < n; ++i) workers_.emplace_back([this, i] { worker(i); });
        } catch (...) { stop(); throw; }
    }

    ~ScanPool() { stop(); }
    bool cancelled() const { return cancel_ && cancel_(); }

    void submit(std::vector<uint8_t>&& buf, const std::string& source, uint64_t freshBytes = 0,
                uint64_t origin = 0, bool knownOffset = false,
                bool cutHead = false, bool cutTail = false, Utf16Order order = Utf16Order::Detect) {
        std::size_t sz = buf.size();
        std::unique_lock lk(m_);
        drained_.wait(lk, [&] { return failure_ || !inFlightBytes_ ||
            (sz <= maxInFlight_ && inFlightBytes_ <= maxInFlight_ - sz); });
        if (failure_) std::rethrow_exception(failure_);
        if (cancelled()) return;
        q_.push_back(Task{std::move(buf), source, freshBytes ? freshBytes : sz, origin,
                          knownOffset, cutHead, cutTail, order});
        inFlightBytes_ += sz;
        cv_.notify_one();
    }

    std::vector<Group> finish() {
        stop();
        if (failure_) std::rethrow_exception(failure_);
        if (progress_) progress_->merging = true;
        return mergeSinks(sinks_);
    }

private:
    struct Task {
        std::vector<uint8_t> buf; std::string source;
        uint64_t freshBytes, origin; bool knownOffset, cutHead, cutTail;
        Utf16Order order;
    };

    void stop() {
        { std::unique_lock lk(m_); done_ = true; }
        cv_.notify_all();
        for (auto& t : workers_) if (t.joinable()) t.join();
    }

    void worker(unsigned idx) {
        if (auto enter = poolSetup().enter) enter();
        for (;;) {
            Task task;
            {
                std::unique_lock lk(m_);
                cv_.wait(lk, [&] { return done_ || !q_.empty(); });
                if (q_.empty()) { if (done_) return; else continue; }
                task = std::move(q_.front());
                q_.pop_front();
            }
            try {
                if (!cancelled()) {
                    if (pause_) pause_();
                    if (!cancelled()) {
                        det_.scan(task.buf.data(), task.buf.size(), task.source, sinks_[idx],
                                  task.origin, task.knownOffset, task.cutHead, task.cutTail, task.order);
                        if (progress_) progress_->completed += task.freshBytes;
                    }
                }
            } catch (...) {
                std::unique_lock lk(m_);
                if (!failure_) failure_ = std::current_exception();
            }
            {
                std::unique_lock lk(m_);
                inFlightBytes_ -= task.buf.size();
            }
            drained_.notify_all();
        }
    }

    const Detector& det_;
    std::vector<Sink> sinks_;
    std::vector<std::thread> workers_;
    std::mutex m_;
    std::condition_variable cv_, drained_;
    std::deque<Task> q_;
    bool done_ = false;
    std::size_t inFlightBytes_ = 0;
    std::size_t maxInFlight_;
    ScanProgress* progress_;
    std::function<bool()> cancel_;
    std::function<void()> pause_;
    std::exception_ptr failure_;
};


inline bool scanFileInto(const std::filesystem::path& path, ScanPool& pool, const DriverLimits& lim,
                         const std::function<void(uint64_t)>& progress = {},
                         uint64_t byteLimit = std::numeric_limits<uint64_t>::max(),
                         const std::function<void()>& pause = {}) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    if (lim.rangeEnd && lim.rangeEnd <= lim.rangeStart) return false;
    if (lim.rangeStart) f.seekg(static_cast<std::streamoff>(lim.rangeStart));
    if (!f) return false;
    const std::string label = pathUtf8(path);
    auto order = Utf16Order::Detect;
    std::vector<uint8_t> tail;
    uint64_t done = 0;
    const auto rangeLimit = lim.rangeEnd ? lim.rangeEnd - lim.rangeStart :
                            std::numeric_limits<uint64_t>::max();
    byteLimit = std::min(byteLimit, rangeLimit);
    while (done < byteLimit) {
        if (pause) pause();
        if (pool.cancelled()) return true;
        const auto want = std::min<uint64_t>(lim.window, byteLimit - done);
        const auto prefix = tail.size();
        auto buf = std::move(tail);
        buf.resize(prefix + static_cast<std::size_t>(want));
        f.read(reinterpret_cast<char*>(buf.data() + prefix), static_cast<std::streamsize>(want));
        const auto got = static_cast<std::size_t>(f.gcount());
        if (!got) break;
        buf.resize(prefix + got);
        if (!done && !lim.rangeStart) order = utf16Bom(buf);
        done += got;
        if (progress) progress(done);
        const bool more = done < byteLimit && got == want;
        if (more) {
            const auto keep = std::min(lim.overlap, buf.size());
            tail.reserve(keep + static_cast<std::size_t>(std::min<uint64_t>(lim.window, byteLimit - done)));
            tail.assign(buf.end() - keep, buf.end());
        }
        pool.submit(std::move(buf), label, got, lim.rangeStart + done - got - prefix, true, prefix != 0, more, order);
        if (!f) break;
    }
    return !f.bad();
}

} // namespace ur
