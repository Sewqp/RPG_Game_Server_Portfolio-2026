#pragma once
#include <memory>
#include <mutex>
#include <vector>
#include <cstddef>

class PacketBufferPool {
public:
    static constexpr size_t BLOCK_SIZE = 512; // RingBuffer::MAX_PACKET_SIZE와 동일

    static PacketBufferPool& GetInstance();

    std::shared_ptr<char[]> Acquire();

private:
    PacketBufferPool() = default;
    ~PacketBufferPool();
    PacketBufferPool(const PacketBufferPool&) = delete;
    PacketBufferPool& operator=(const PacketBufferPool&) = delete;

    void Release(char* block);

    std::mutex          m_lock;
    std::vector<char*>  m_freeList;
};
