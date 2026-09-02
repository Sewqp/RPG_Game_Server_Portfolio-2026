#include "PacketBufferPool.h"

PacketBufferPool& PacketBufferPool::GetInstance() {
    static PacketBufferPool instance;
    return instance;
}

PacketBufferPool::~PacketBufferPool() {
    for (char* block : m_freeList)
        delete[] block;
}

std::shared_ptr<char[]> PacketBufferPool::Acquire() {
    char* block = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_lock);
        if (!m_freeList.empty()) {
            block = m_freeList.back();
            m_freeList.pop_back();
        }
    }
    if (!block)
        block = new char[BLOCK_SIZE];

    return std::shared_ptr<char[]>(block, [this](char* p) { Release(p); });
}

void PacketBufferPool::Release(char* block) {
    std::lock_guard<std::mutex> lock(m_lock);
    m_freeList.push_back(block);
}
