#pragma once
#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>
#ifdef EB_VITA_PLATFORM
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr/thread.h>
#endif
namespace vita {
inline int set_current_thread_affinity(int mask) noexcept {
#ifdef EB_VITA_PLATFORM
    return mask == 0 ? 0 : sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), mask);
#else
    (void)mask;
    return 0;
#endif
}
class FramePreparationWorker {
public:
    static constexpr std::size_t pixel_count = 256 * 224;
    struct PreparedFrame { int slot = -1; std::uint64_t frame = 0; const std::uint32_t* pixels = nullptr; };
    explicit FramePreparationWorker(int mask = 0) : worker_([this, mask] { run(mask); }) {
        std::unique_lock lock(mutex_); started_cv_.wait(lock, [&] { return started_; });
        if (startup_error_ < 0) { lock.unlock(); stop(); throw std::runtime_error("Could not assign the Vita graphics worker to its CPU core."); }
    }
    ~FramePreparationWorker() { stop(); }
    FramePreparationWorker(const FramePreparationWorker&) = delete;
    FramePreparationWorker& operator=(const FramePreparationWorker&) = delete;
    int submit(std::span<const std::uint32_t> pixels, std::uint64_t frame) {
        if (pixels.size() != pixel_count) throw std::invalid_argument("Unexpected Vita framebuffer dimensions.");
        std::unique_lock lock(mutex_);
        free_cv_.wait(lock, [&] { return stopping_ || find_free_slot() >= 0; });
        check_worker();
        const int index = find_free_slot();
        if (index < 0) throw std::runtime_error("Vita graphics worker stopped before accepting a frame.");
        auto& slot = slots_[static_cast<std::size_t>(index)]; slot.state = State::Filling; lock.unlock();
        std::copy(pixels.begin(), pixels.end(), slot.source.begin()); slot.frame = frame;
        lock.lock(); slot.state = State::Queued; queue_[queue_tail_] = index;
        queue_tail_ = (queue_tail_ + 1) % queue_.size(); ++queued_; work_cv_.notify_one(); return index;
    }
    PreparedFrame wait(int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= slots_.size()) throw std::invalid_argument("Invalid Vita graphics frame slot.");
        std::unique_lock lock(mutex_);
        ready_cv_.wait(lock, [&] { return stopping_ || slots_[static_cast<std::size_t>(index)].state == State::Ready; });
        check_worker(); auto& slot = slots_[static_cast<std::size_t>(index)];
        if (slot.state != State::Ready) throw std::runtime_error("Vita graphics worker stopped before preparing a frame.");
        return {index, slot.frame, slot.staged.data()};
    }
    void release(int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= slots_.size()) throw std::invalid_argument("Invalid Vita graphics frame slot.");
        std::lock_guard lock(mutex_); auto& slot = slots_[static_cast<std::size_t>(index)];
        if (slot.state != State::Ready) throw std::logic_error("Vita graphics frame released before preparation completed.");
        slot.state = State::Free; free_cv_.notify_one();
    }
private:
    enum class State : std::uint8_t { Free, Filling, Queued, Processing, Ready };
    struct Slot {
        alignas(64) std::array<std::uint32_t, pixel_count> source{};
        alignas(64) std::array<std::uint32_t, pixel_count> staged{};
        std::uint64_t frame = 0; State state = State::Free;
    };
    int find_free_slot() const noexcept {
        for (std::size_t i = 0; i < slots_.size(); ++i) if (slots_[i].state == State::Free) return static_cast<int>(i);
        return -1;
    }
    void check_worker() const {
        if (startup_error_ < 0) throw std::runtime_error("Vita graphics worker CPU affinity failed.");
        if (worker_error_) std::rethrow_exception(worker_error_);
    }
    void run(int mask) noexcept {
        const int affinity = set_current_thread_affinity(mask);
        { std::lock_guard lock(mutex_); startup_error_ = affinity; started_ = true; }
        started_cv_.notify_all(); if (affinity < 0) return;
        for (;;) {
            int index = -1;
            {
                std::unique_lock lock(mutex_); work_cv_.wait(lock, [&] { return stopping_ || queued_ != 0; });
                if (stopping_ && queued_ == 0) return;
                index = queue_[queue_head_]; queue_head_ = (queue_head_ + 1) % queue_.size(); --queued_;
                slots_[static_cast<std::size_t>(index)].state = State::Processing;
            }
            try {
                const auto& source = slots_[static_cast<std::size_t>(index)].source;
                auto& staged = slots_[static_cast<std::size_t>(index)].staged;
                std::copy(source.begin(), source.end(), staged.begin());
            } catch (...) { std::lock_guard lock(mutex_); if (!worker_error_) worker_error_ = std::current_exception(); }
            { std::lock_guard lock(mutex_); slots_[static_cast<std::size_t>(index)].state = State::Ready; }
            ready_cv_.notify_all();
        }
    }
    void stop() noexcept {
        { std::lock_guard lock(mutex_); stopping_ = true; }
        work_cv_.notify_all(); ready_cv_.notify_all(); free_cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    std::array<Slot, 2> slots_{};
    std::array<int, 2> queue_{};
    std::size_t queue_head_ = 0, queue_tail_ = 0, queued_ = 0;
    mutable std::mutex mutex_;
    std::condition_variable work_cv_, ready_cv_, free_cv_, started_cv_;
    std::thread worker_;
    bool started_ = false, stopping_ = false;
    int startup_error_ = 0;
    std::exception_ptr worker_error_;
};

// APU clocking and DSP synthesis stay on the simulation core; this worker
// moves only completed PCM buffers to the audio device queue.
class AudioSubmissionWorker {
public:
    using Consumer = std::function<void(std::span<const std::int16_t>)>;
    explicit AudioSubmissionWorker(Consumer consumer, int mask = 0) : consumer_(std::move(consumer)) {
        if (!consumer_) throw std::invalid_argument("Vita audio worker requires a sample consumer.");
        for (auto& packet : packets_) packet.samples.reserve(2048);
        worker_ = std::thread([this, mask] { run(mask); });
        std::unique_lock lock(mutex_); started_cv_.wait(lock, [&] { return started_; });
        if (startup_error_ < 0) { lock.unlock(); stop(); throw std::runtime_error("Could not assign the Vita audio worker to its CPU core."); }
    }
    ~AudioSubmissionWorker() { stop(); }
    AudioSubmissionWorker(const AudioSubmissionWorker&) = delete;
    AudioSubmissionWorker& operator=(const AudioSubmissionWorker&) = delete;
    int acquire() {
        std::unique_lock lock(mutex_);
        free_cv_.wait(lock, [&] { return stopping_ || find_free_packet() >= 0 || worker_error_; });
        check_worker(); const int index = find_free_packet();
        if (index < 0) throw std::runtime_error("Vita audio worker stopped before accepting samples.");
        packets_[static_cast<std::size_t>(index)].state = State::Filling; return index;
    }
    std::vector<std::int16_t>& samples(int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= packets_.size()) throw std::invalid_argument("Invalid Vita audio packet.");
        return packets_[static_cast<std::size_t>(index)].samples;
    }
    void submit(int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= packets_.size()) throw std::invalid_argument("Invalid Vita audio packet.");
        std::lock_guard lock(mutex_); check_worker(); auto& packet = packets_[static_cast<std::size_t>(index)];
        if (packet.state != State::Filling) throw std::logic_error("Vita audio packet submitted in an invalid state.");
        packet.state = State::Queued; queue_[queue_tail_] = index; queue_tail_ = (queue_tail_ + 1) % queue_.size();
        ++queued_; work_cv_.notify_one();
    }
    void drain() {
        std::unique_lock lock(mutex_); drained_cv_.wait(lock, [&] { return all_free() || worker_error_; }); check_worker();
    }
private:
    enum class State : std::uint8_t { Free, Filling, Queued, Processing };
    struct Packet { std::vector<std::int16_t> samples; State state = State::Free; };
    int find_free_packet() const noexcept {
        for (std::size_t i = 0; i < packets_.size(); ++i) if (packets_[i].state == State::Free) return static_cast<int>(i);
        return -1;
    }
    bool all_free() const noexcept {
        return std::all_of(packets_.begin(), packets_.end(), [](const Packet& p) { return p.state == State::Free; });
    }
    void check_worker() const {
        if (startup_error_ < 0) throw std::runtime_error("Vita audio worker CPU affinity failed.");
        if (worker_error_) std::rethrow_exception(worker_error_);
    }
    void run(int mask) noexcept {
        const int affinity = set_current_thread_affinity(mask);
        { std::lock_guard lock(mutex_); startup_error_ = affinity; started_ = true; }
        started_cv_.notify_all(); if (affinity < 0) return;
        for (;;) {
            int index = -1;
            {
                std::unique_lock lock(mutex_); work_cv_.wait(lock, [&] { return stopping_ || queued_ != 0; });
                if (stopping_ && queued_ == 0) return;
                index = queue_[queue_head_]; queue_head_ = (queue_head_ + 1) % queue_.size(); --queued_;
                packets_[static_cast<std::size_t>(index)].state = State::Processing;
            }
            try { consumer_(packets_[static_cast<std::size_t>(index)].samples); }
            catch (...) { std::lock_guard lock(mutex_); if (!worker_error_) worker_error_ = std::current_exception(); }
            { std::lock_guard lock(mutex_); packets_[static_cast<std::size_t>(index)].state = State::Free; }
            free_cv_.notify_all(); drained_cv_.notify_all();
        }
    }
    void stop() noexcept {
        { std::lock_guard lock(mutex_); stopping_ = true; }
        work_cv_.notify_all(); free_cv_.notify_all(); drained_cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    Consumer consumer_;
    std::array<Packet, 3> packets_{};
    std::array<int, 3> queue_{};
    std::size_t queue_head_ = 0, queue_tail_ = 0, queued_ = 0;
    std::mutex mutex_;
    std::condition_variable work_cv_, free_cv_, drained_cv_, started_cv_;
    std::thread worker_;
    bool started_ = false, stopping_ = false;
    int startup_error_ = 0;
    std::exception_ptr worker_error_;
};
} // namespace vita
