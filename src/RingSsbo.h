#pragma once

#include <glad/glad.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

// CPU-written, GPU-read buffer. A rendered frame can upload each buffer once.
class RingSsbo {
    struct Completion {
        ~Completion();
        void Wait();
        GLsync fence = nullptr;
    };

public:
    static constexpr std::size_t kSlots = 3;
    class Frame {
    public:
        Frame();
        ~Frame();
        Frame(const Frame&) = delete;
        Frame& operator=(const Frame&) = delete;
    private:
        friend class RingSsbo;
        std::uint64_t m_index;
        std::shared_ptr<Completion> m_completion;
        RingSsbo* m_first = nullptr;
    };

    RingSsbo() = default;
    ~RingSsbo();
    RingSsbo(const RingSsbo&) = delete;
    RingSsbo& operator=(const RingSsbo&) = delete;

    void Upload(const void* data, std::size_t bytes);
    void Bind(GLuint binding) const;
    GLuint Id() const;

private:
    struct Slot {
        GLuint buffer = 0;
        void* mapping = nullptr;
        std::size_t capacity = 0;
        std::shared_ptr<Completion> completion;
    };
    static void Release(Slot& slot);

    static Frame* s_frame;
    static std::uint64_t s_nextFrame;
    std::array<Slot, kSlots> m_slots{};
    std::size_t m_currentSlot = 0;
    std::uint64_t m_uploadFrame = UINT64_MAX;
    RingSsbo* m_next = nullptr;
};
