#include "IocpCore.h"
#include "AsyncLogger.h"
#include "SessionManager.h"
#include "Session.h"
#include "Acceptor.h"
#include <algorithm>

IocpCore::IocpCore() : m_hIocp(INVALID_HANDLE_VALUE), m_isRunning(false) {}

IocpCore::~IocpCore() {
    {
        std::lock_guard lock(jobsMutex_);
        m_isRunning = false;
    }
    ready_.notify_all();
    for(auto& thread:handlers_) if(thread.joinable()) thread.join();

    // GQCS에서 블로킹 중인 워커를 깨우기 위해 스레드 수만큼 가짜 완료 통보 전송
    if (m_hIocp != INVALID_HANDLE_VALUE) {
        for (size_t i = 0; i < m_workerThreads.size(); ++i) {
            PostQueuedCompletionStatus(m_hIocp, 0, 0, NULL);
        }
    }

    for (auto& thread : m_workerThreads) {
        if (thread.joinable()) {
            thread.join();
        }
    }

    if (m_hIocp != INVALID_HANDLE_VALUE) {
        CloseHandle(m_hIocp);
    }
}

void IocpCore::Init() {
    m_hIocp = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
    if (m_hIocp == INVALID_HANDLE_VALUE) {
        AsyncLogger::GetInstance().LogError("IOCP 생성 실패");
    }
}

void IocpCore::Start(unsigned completionThreads) {
    m_isRunning = true;

    for(int i=0;i<4;i++) handlers_.emplace_back(&IocpCore::HandleReceives,this);
    const unsigned numThreads = completionThreads ? completionThreads : (std::max)(1u,std::thread::hardware_concurrency()) * 2;
    for (unsigned i = 0; i < numThreads; ++i) {
        m_workerThreads.emplace_back(&IocpCore::WorkerThreadMain, this);
    }
}

bool IocpCore::QueueReceive(const std::shared_ptr<Session>& s,int bytes) {
    {
        std::lock_guard lock(jobsMutex_);
        if(!m_isRunning || jobs_.size()>=MAX_QUEUED) return false;
        jobs_.push_back({s,bytes});
    }
    ready_.notify_one();
    return true;
}

void IocpCore::HandleReceives() {
    while(true){
        ReceiveJob job{};
        {
            std::unique_lock lock(jobsMutex_);
            ready_.wait(lock,[this]{return !m_isRunning || !jobs_.empty();});
            if(jobs_.empty()) return;
            job=std::move(jobs_.front());
            jobs_.pop_front();
        }
        try {
            job.session->OnRecvCompleted(job.bytes);
            // 이 시점까지는 새 WSARecv를 걸지 않아 같은 세션의 처리 순서를 보장한다.
            if(m_isRunning) job.session->PostRecv();
        } catch(const std::exception& e) {
            SessionManager::GetInstance().RemoveSession(job.session->GetId());
            AsyncLogger::GetInstance().LogError(std::string("Receive handler: ")+e.what());
        }
    }
}

void IocpCore::WorkerThreadMain() {
    while (m_isRunning) {
        DWORD      bytesTransferred = 0;
        ULONG_PTR  completionKey = 0;
        LPOVERLAPPED overlapped = nullptr;

        BOOL ret = GetQueuedCompletionStatus(
            m_hIocp,
            &bytesTransferred,
            &completionKey,
            &overlapped,
            INFINITE
        );

        if (!m_isRunning) break;

        try {
            if (overlapped == nullptr) {
                AsyncLogger::GetInstance().LogError("overlapped가 nullptr입니다.");
                continue;
            }

            ExOverlapped* exOver = reinterpret_cast<ExOverlapped*>(overlapped);

            if (exOver->io_type == IO_TYPE::ACCEPT) {
                AcceptOverlapped* acceptOver = reinterpret_cast<AcceptOverlapped*>(exOver);
                m_acceptor->OnAcceptCompleted(acceptOver);
                continue;
            }

            auto session = std::move(exOver->keepAlive);
            if (!session) continue;
            if (!ret || bytesTransferred == 0) {
                if (exOver->io_type == IO_TYPE::SEND) session->SendCompleted(0);
                SessionManager::GetInstance().RemoveSession(session->GetId());
                continue;
            }

            switch (exOver->io_type) {
            case IO_TYPE::RECV:
                if(!QueueReceive(session,static_cast<int>(bytesTransferred))) {
                    SessionManager::GetInstance().RemoveSession(session->GetId());
                    AsyncLogger::GetInstance().LogError("Receive queue full or stopping");
                }
                break;
            case IO_TYPE::SEND:
                session->SendCompleted(bytesTransferred);
                break;
            default:
                AsyncLogger::GetInstance().LogError("알 수 없는 IO_TYPE입니다.");
                break;
            }
        }
        catch (const std::exception& e) {
            AsyncLogger::GetInstance().LogError(
                "WorkerThread 예외 발생: " + std::string(e.what()));
        }
    }
}