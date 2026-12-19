// Local test host. Credentials and ports belong to disposable services from run.py.
#include "IocpCore.h"
#include "DBManager.h"
#include "RedisManager.h"
#include "AsyncLogger.h"
#include "PacketHandler.h"
#include "SyncWorker.h"
#include "RoomManager.h"
#include "SessionManager.h"
#include <cassert>
#include <iostream>
#include <cstdlib>
#include <barrier>
#include <thread>
#include <vector>
#include <string>
std::atomic<uint64_t> GSessionIdAllocator{0};
AsyncLogger::AsyncLogger() {}
AsyncLogger::~AsyncLogger() {}
void AsyncLogger::Log(const std::string&) {}
void AsyncLogger::LogError(const std::string&) {}
void Acceptor::OnAcceptCompleted(AcceptOverlapped*) {}
static unsigned port;
#define mysql_real_connect(a,b,c,d,e,f,g,h) mysql_real_connect(a,b,c,d,e,port,g,h)
// Simulate an ambiguous return after MySQL has actually committed.
// This hook exists only in the integration-test translation unit.
static std::atomic<bool> pauseCommit{}, resumeCommit{}, failBefore{};
static int CommitWithFault(MYSQL* db){
    if(failBefore.exchange(false)) return 1;
    if(!pauseCommit.exchange(false)) return mysql_commit(db);
    std::cout<<"HOLDING"<<std::endl;
    for(int i=0;i<1000 && !resumeCommit.load();i++) Sleep(10);
    assert(resumeCommit.load());
    const auto status=mysql_commit(db);
    assert(!status);
    return 1;
}
#define mysql_commit(db) CommitWithFault(db)
#include "Dbmanager.cpp"
#undef mysql_commit
#undef mysql_real_connect
static void rooms() {
    // Deliberately test manager concurrency separately from socket login and SQL.
    auto& m=RoomManager::GetInstance();
    std::vector<std::shared_ptr<Session>> s;
    for(int i=0;i<32;i++) s.push_back(std::make_shared<Session>(INVALID_SOCKET));
    std::vector<PKT_DungeonResult> entered(32);
    std::barrier gate(32);
    std::vector<std::thread> callers;
    for(int i=0;i<32;i++) callers.emplace_back([&,i]{
        gate.arrive_and_wait();
        entered[i]=m.Enter(*s[i],i+1,i+1,27);
    });
    for(auto& t:callers)t.join();
    assert(m.Count()==8);
    std::unordered_map<uint64_t,int> counts;
    for(auto v:entered){assert(v.code==DungeonCode::Ok);++counts[v.room_id];}
    for(auto [id,n]:counts) assert(n==4);
    for(auto& player:s)m.Disconnect(*player);
    assert(!m.Count());
    // Race a new player's arrival against the last player's departure.
    std::barrier sync(2);
    PKT_DungeonResult prev{}, next{};
    std::thread leaving([&]{
        for(int i=0;i<1000;i++){
            sync.arrive_and_wait();
            auto v=m.Leave(s[0]->GetId(),1,27,prev.room_id);
            assert(v.code==DungeonCode::Left);
            sync.arrive_and_wait();
        }
    });
    for(int i=0;i<1000;i++){
        s[0]=std::make_shared<Session>(INVALID_SOCKET);
        s[1]=std::make_shared<Session>(INVALID_SOCKET);
        prev=m.Enter(*s[0],1,1,27);
        sync.arrive_and_wait();
        next=m.Enter(*s[1],2,2,27);
        sync.arrive_and_wait();
        auto state=m.Act(s[1]->GetId(),next.room_id,0,false);
        assert(state.code==DungeonCode::Ok && state.players==1 && m.Count()==1);
        m.Disconnect(*s[1]);
        assert(m.Count()==0);
    }
    leaving.join();
    // 4 players x 2 identical attacks. One application per member regardless of lock order.
    std::barrier launch(9);
    uint64_t room=0;
    std::vector<std::thread> attackers;
    std::array<PKT_DungeonResult,8> replies{};
    for(int i=0;i<8;++i) attackers.emplace_back([&,i]{
        for(int j=0;j<1000;++j){
            launch.arrive_and_wait();
            replies[i]=m.Act(s[i/2]->GetId(),room,0,true);
            launch.arrive_and_wait();
        }
    });
    for(int j=0;j<1000;++j){
        for(int i=0;i<4;++i){
            s[i]=std::make_shared<Session>(INVALID_SOCKET);
            auto in=m.Enter(*s[i],i+1,i+1,27);
            if(i==0)room=in.room_id;
            assert(in.room_id==room);
        }
        launch.arrive_and_wait();launch.arrive_and_wait();
        for(int i=0;i<4;i++){
            auto a=replies[2*i].code,b=replies[2*i+1].code;
            assert((a==DungeonCode::Ok && b==DungeonCode::Stale) ||
                   (b==DungeonCode::Ok && a==DungeonCode::Stale));
            const auto state=m.Act(s[i]->GetId(),room,0,false);
            assert(state.revision==4 && state.enemy_hp==10 && state.next_attack==1);
            m.Disconnect(*s[i]);
        }
        assert(!m.Count());
    }
    for(auto& t:attackers)t.join();
    std::cout<<"ROOM concurrent_entries=32 rooms=8 per_room=4 last_leave_races=1000 lost=0"<<std::endl;
}
int main(int argc,char** argv) {
    assert(argc==3);
    WSADATA ws;assert(!WSAStartup(MAKEWORD(2,2),&ws));
    port=atoi(argv[1]); int rp=atoi(argv[2]);assert(port>10000 && rp>10000);
    auto pw=getenv("QA_TEST_PW");assert(pw&&*pw);
    auto& cache=RedisManager::GetInstance();cache.Init("127.0.0.1",rp);
    DBManager::GetInstance().Init("127.0.0.1","root",pw,"test_owner");
    PKT_CharacterStat st{{sizeof(PKT_CharacterStat),PacketID::CHARACTER_STAT_INFO},1,2,100,73,10,8,static_cast<Status>(1),27};
    auto& worker=SyncWorker::GetInstance();
    rooms();
    IocpCore core;core.Init();core.Start(1);
    SOCKET ls=socket(AF_INET,SOCK_STREAM,0);
    sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(ls,(sockaddr*)&a,sizeof(a))==0 && listen(ls,8)==0);
    int len=sizeof(a);assert(getsockname(ls,(sockaddr*)&a,&len)==0);
    std::cout<<"PORT "<<ntohs(a.sin_port)<<std::endl;
    std::string cmd;
    bool started=false;
    while (std::cin>>cmd) {
        if (cmd=="accept") {
            SOCKET peer=accept(ls,nullptr,nullptr);
            assert(peer!=INVALID_SOCKET && CreateIoCompletionPort((HANDLE)peer,core.GetHandle(),1,0));
            auto s=std::make_shared<Session>(peer);
            SessionManager::GetInstance().AddSession(s);
            s->PostRecv();
        } else if(cmd=="attacks"){
            std::cout<<"RACE rounds=1000 threads=8 first=4000 duplicate=4000 final_revision=4"<<std::endl;
            continue;
        } else if(cmd=="precommit"){
            failBefore=true;
        } else if(cmd=="hold"){
            resumeCommit=false;pauseCommit=true;
        } else if(cmd=="release"){
            resumeCommit=true;
        } else if (cmd=="rooms") {
            std::cout<<"COUNT "<<RoomManager::GetInstance().Count()<<std::endl;
            continue;
        } else if (cmd=="replay") {
            std::string run;
            std::cin>>run;
            assert(run.size()==32 && DBManager::GetInstance().GrantDungeon(run,27,{{1,1}},100));
        } else if (cmd=="invalid") {
            auto wrong=st;
            assert(!cache.SetCharacterStat(2,wrong));
            wrong.hp=101;assert(!cache.SetCharacterStat(1,wrong));
            wrong=st;wrong.mp=11;assert(!cache.SetCharacterStat(1,wrong));
            wrong=st;wrong.hp=0;assert(!cache.SetCharacterStat(1,wrong));
            wrong=st;wrong.level=0;assert(!cache.SetCharacterStat(1,wrong));
            assert(cache.GetDirtyIds().empty());
        } else if (cmd=="damage") {
            assert(cache.SetCharacterStat(1,st));
        } else if (cmd=="start" && !started) {
            worker.Start();started=true;
        } else if (cmd=="stop") {
            if (started) worker.Stop();
            break;
        } else return 4;
        std::cout<<"OK "<<cmd<<std::endl;
    }
    closesocket(ls);
    return 0;
}
