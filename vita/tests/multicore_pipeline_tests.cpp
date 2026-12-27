#include "../src/multicore_pipeline.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <iostream>
#include <stdexcept>

int main() {
    try {
        vita::FramePreparationWorker graphics;
        std::array<std::uint32_t, vita::FramePreparationWorker::pixel_count> frame{};
        for (std::size_t i = 0; i < frame.size(); ++i)
            frame[i] = static_cast<std::uint32_t>((i * 2654435761u) ^ (i >> 3));

        const int frame_slot = graphics.submit(frame, 17);
        const auto prepared = graphics.wait(frame_slot);
        if (prepared.frame != 17 ||
            !std::equal(frame.begin(), frame.end(), prepared.pixels))
            throw std::runtime_error("graphics worker changed frame order or pixels");
        graphics.release(prepared.slot);

        std::atomic<std::size_t> submitted_samples{0};
        std::atomic<std::int64_t> submitted_sum{0};
        vita::AudioSubmissionWorker audio([&](std::span<const std::int16_t> samples) {
            submitted_samples.fetch_add(samples.size(), std::memory_order_relaxed);
            std::int64_t sum = 0;
            for (const auto sample : samples)
                sum += sample;
            submitted_sum.fetch_add(sum, std::memory_order_relaxed);
        });
        for (int batch = 0; batch < 3; ++batch) {
            const int packet = audio.acquire();
            auto& samples = audio.samples(packet);
            samples.clear();
            samples.push_back(static_cast<std::int16_t>(batch + 1));
            samples.push_back(static_cast<std::int16_t>(batch + 2));
            audio.submit(packet);
        }
        audio.drain();
        if (submitted_samples.load() != 6 || submitted_sum.load() != 15)
            throw std::runtime_error("audio worker lost, duplicated, or reordered PCM data");

        std::cout << "Vita multicore worker contract tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
