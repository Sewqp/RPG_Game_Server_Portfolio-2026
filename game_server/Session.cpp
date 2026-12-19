#include "Session.h"
#include "SessionManager.h"
#include "AsyncLogger.h"
#include "PacketHandler.h"
#include "PacketBufferPool.h"
#include <cstring>

extern std::atomic<uint64_t> GSessionIdAllocator;

Session::Session(SOCKET sock)
    : m_sock(sock)
    , m_sessionId(++GSessionIdAllocator)
{
    m_recvOverlapped.base = {};
    m_sendOverlapped.base = {};
    AsyncLogger::GetInstance().Log("Session Created. ID: " + std::to_string(m_sessionId));
}

Session::~Session() {
    if (m_sock != INVALID_SOCKET) {
        closesocket(m_sock);
        m_sock = INVALID_SOCKET;
    }
    AsyncLogger::GetInstance().Log("Session Destroyed. ID: " + std::to_string(m_sessionId));
}

void Session::PostRecv() {
    ZeroMemory(&m_recvOverlapped, sizeof(OVERLAPPED));
    m_recvOverlapped.io_type = IO_TYPE::RECV;
    m_recvOverlapped.keepAlive = shared_from_this();
    m_recvOverlapped.wsa_buf.buf = m_recvBuffer.data();
    m_recvOverlapped.wsa_buf.len = static_cast<ULONG>(m_recvBuffer.size());

    DWORD flags = 0;
    int result = WSARecv(
        m_sock,
        &m_recvOverlapped.wsa_buf,
        1,
        NULL,
        &flags,
        reinterpret_cast<LPWSAOVERLAPPED>(&m_recvOverlapped),
        NULL
    );

    if (result == SOCKET_ERROR) {
        int error = WSAGetLastError();
        if (error != WSA_IO_PENDING) {
            m_recvOverlapped.keepAlive.reset();
            SessionManager::GetInstance().RemoveSession(m_sessionId);
            AsyncLogger::GetInstance().LogError(
                "PostRecv Failed. Error Code: " + std::to_string(error));
        }
    }
}

void Session::PostSend(char* data, size_t size) {
    if (!data || !size || size > PacketBufferPool::BLOCK_SIZE) {
        AsyncLogger::GetInstance().LogError(
            "PostSend 크기 초과. Size: " + std::to_string(size));
        return;
    }

    PacketBuffer sendData;
    sendData.buffer = PacketBufferPool::GetInstance().Acquire();
    sendData.size = size;
    std::memcpy(sendData.data(), data, size);
    {
        std::lock_guard<std::mutex> lock(m_sendLock);
        if (m_sendStopped) return;
        m_sendQueue.push(std::move(sendData));
        if (m_isSending) return;
        m_isSending = true;
    }
    RegisterSend();
}

void Session::RegisterSend() {
    std::lock_guard<std::mutex> lock(m_sendLock);

    if (m_sendQueue.empty()) {
        m_isSending = false;
        return;
    }

    PacketBuffer& data = m_sendQueue.front();

    // [base만 초기화 — shared_ptr까지 날리면 안 됨]
    ZeroMemory(&m_sendOverlapped, sizeof(OVERLAPPED));
    m_sendOverlapped.io_type = IO_TYPE::SEND;
    m_sendOverlapped.wsa_buf.buf = data.data() + m_sendOffset;
    m_sendOverlapped.wsa_buf.len = static_cast<ULONG>(data.size - m_sendOffset);
    m_sendOverlapped.keepAlive = shared_from_this(); // [Overlapped에 수명 연결]

    DWORD sendBytes = 0;
    int result = WSASend(
        m_sock,
        &m_sendOverlapped.wsa_buf,
        1,
        &sendBytes,
        0,
        reinterpret_cast<LPWSAOVERLAPPED>(&m_sendOverlapped),
        NULL
    );

    if (result == SOCKET_ERROR) {
        int error = WSAGetLastError();
        if (error != WSA_IO_PENDING) {
            m_sendOverlapped.keepAlive.reset();
            StopSendLocked();
            AsyncLogger::GetInstance().LogError(
                "WSASend Failed. Error Code: " + std::to_string(error));
        }
    }
}

// 완료 통보를 받았거나 등록 자체가 실패한 경우에만 큐를 비운다.
void Session::StopSendLocked() {
    m_sendStopped = true;
    m_isSending = false;
    m_sendOffset = 0;
    while (!m_sendQueue.empty()) m_sendQueue.pop();
    shutdown(m_sock, SD_BOTH);
}

void Session::SendCompleted(DWORD transferred) {
    {
        std::lock_guard<std::mutex> lock(m_sendLock);
        if (m_sendQueue.empty() || !transferred ||
            transferred > m_sendQueue.front().size - m_sendOffset) {
            StopSendLocked();
            return;
        }
        m_sendOffset += transferred;
        if (m_sendOffset == m_sendQueue.front().size) {
            m_sendQueue.pop();
            m_sendOffset = 0;
        }
    }
    RegisterSend();
}

void Session::OnRecvCompleted(int bytes) {
    if (!m_ringBuffer.Write(m_recvBuffer.data(), bytes)) {
        AsyncLogger::GetInstance().LogError(
            "RingBuffer 오버플로우. SessionID: " + std::to_string(m_sessionId));
        return;
    }
    while (auto pkt = m_ringBuffer.TryAssemblePacket())
        PacketHandler::GetInstance().Handle(shared_from_this(), pkt->data(), pkt->size);
}
