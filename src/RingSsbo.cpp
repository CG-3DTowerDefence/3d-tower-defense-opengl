#include "RingSsbo.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <stdexcept>

RingSsbo::Frame* RingSsbo::s_frame = nullptr;
std::uint64_t RingSsbo::s_nextFrame = 0;

RingSsbo::Completion::~Completion() {
    if (fence) glDeleteSync(fence);
}

void RingSsbo::Completion::Wait() {
    if (!fence) return;
    GLenum result = glClientWaitSync(fence, 0, 0);
    if (result == GL_TIMEOUT_EXPIRED) result = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1'000'000);
    while (result == GL_TIMEOUT_EXPIRED) result = glClientWaitSync(fence, 0, 1'000'000);
    if (result == GL_WAIT_FAILED) throw std::runtime_error("RingSsbo fence wait failed");
    glDeleteSync(fence);
    fence = nullptr;
}

RingSsbo::Frame::Frame() : m_index(s_nextFrame++), m_completion(std::make_shared<Completion>()) {
    assert(s_frame == nullptr);
    s_frame = this;
}

RingSsbo::Frame::~Frame() {
    if (m_first) {
        m_completion->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (!m_completion->fence) glFinish();
        for (auto* ring = m_first; ring; ring = ring->m_next) {
            ring->m_slots[ring->m_currentSlot].completion = m_completion;
        }
    }
    s_frame = nullptr;
}

RingSsbo::~RingSsbo() {
    for (auto& slot : m_slots) Release(slot);
}

void RingSsbo::Release(Slot& slot) {
    if (slot.mapping != nullptr) glUnmapNamedBuffer(slot.buffer);
    if (slot.buffer != 0) glDeleteBuffers(1, &slot.buffer);
    slot = {};
}

void RingSsbo::Upload(const void* data, std::size_t bytes) {
    if (!s_frame || m_uploadFrame == s_frame->m_index) {
        throw std::logic_error("RingSsbo requires one upload per rendered frame");
    }
    m_currentSlot = static_cast<std::size_t>(s_frame->m_index % kSlots);
    auto& slot = m_slots[m_currentSlot];
    if (slot.completion) {
        slot.completion->Wait();
        slot.completion.reset();
    }

    const auto required = std::max<std::size_t>(bytes, 256);
    if (slot.capacity < required) {
        const auto capacity = std::max(required, slot.capacity * 2);
        Release(slot);
        glCreateBuffers(1, &slot.buffer);
        constexpr GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        auto size = static_cast<GLsizeiptr>(capacity);
        glNamedBufferStorage(slot.buffer, size, nullptr, flags);
        slot.mapping = glMapNamedBufferRange(slot.buffer, 0, size, flags);
        if (!slot.mapping) throw std::runtime_error("RingSsbo persistent mapping failed");
        slot.capacity = capacity;
    }
    if (bytes > 0) std::memcpy(slot.mapping, data, bytes);
    m_uploadFrame = s_frame->m_index;
    m_next = s_frame->m_first;
    s_frame->m_first = this;
}

void RingSsbo::Bind(GLuint binding) const {
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding, Id());
}

GLuint RingSsbo::Id() const {
    assert(s_frame && m_uploadFrame == s_frame->m_index);
    return m_slots[m_currentSlot].buffer;
}
