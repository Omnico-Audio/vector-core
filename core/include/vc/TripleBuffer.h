#pragma once

#include <atomic>
#include <cstdint>

namespace vc
{
    // Single-writer / single-reader lock-free triple buffer.
    // The writer always has a private slot to fill; publish() hands it over.
    // The reader picks up the newest published slot when it calls acquire().
    // Neither side ever blocks or waits for the other.
    template <typename T>
    class TripleBuffer
    {
    public:
        TripleBuffer() = default;
        TripleBuffer (const TripleBuffer&) = delete;
        TripleBuffer& operator= (const TripleBuffer&) = delete;

        // ---- writer side ----
        T& writeSlot() noexcept { return slots[writeIndex]; }

        void publish() noexcept
        {
            // Swap our slot into the middle and mark it fresh.
            const uint8_t prev = middle.exchange (uint8_t (writeIndex | kFresh), std::memory_order_acq_rel);
            writeIndex = prev & kIndexMask;
        }

        // ---- reader side ----
        // Returns true if a newer value was picked up.
        bool acquire() noexcept
        {
            if ((middle.load (std::memory_order_acquire) & kFresh) == 0)
                return false;
            const uint8_t prev = middle.exchange (readIndex, std::memory_order_acq_rel);
            readIndex = prev & kIndexMask;
            return true;
        }

        const T& readSlot() const noexcept { return slots[readIndex]; }

    private:
        static constexpr uint8_t kFresh = 0x4;
        static constexpr uint8_t kIndexMask = 0x3;

        T slots[3] {};
        uint8_t writeIndex = 0;
        uint8_t readIndex  = 1;
        std::atomic<uint8_t> middle { 2 };
    };
}
