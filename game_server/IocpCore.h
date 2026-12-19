#pragma once
#include <cstdint>
#include <vector>
#include <thread>
#include <atomic>
#include <winsock2.h>
#include <windows.h>
#include "Acceptor.h"
#include <condition_variable>
#include <mutex>
#include <deque>
#include <memory>

class IocpCore {
public:
    IocpCore();
    ~IocpCore();

    void Init();
    void Start(unsigned completionThreads=0);
    void SetAcceptor(Acceptor* acceptor) { m_acceptor = acceptor; }

    HANDLE GetHandle() { return m_hIocp; }

private:
    HANDLE m_hIocp;
    std::vector<std::thread> m_workerThreads;
    std::atomic<bool> m_isRunning;

    void WorkerThreadMain();
    // 세션별로 한 번에 수신 버퍼 하나만 처리한다.
    struct ReceiveJob { std::shared_ptr<class Session> session; int bytes; };
    static constexpr size_t MAX_QUEUED = 4096;
    std::mutex jobsMutex_;
    std::condition_variable ready_;
    std::deque<ReceiveJob> jobs_;
    std::vector<std::thread> handlers_;
    bool QueueReceive(const std::shared_ptr<Session>&, int);
    void HandleReceives();

    Acceptor* m_acceptor = nullptr;
};