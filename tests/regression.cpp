// Compile against a private copy. Only loopback traffic and a fresh, isolated DB.
#include "IocpCore.h"
#include "DBManager.h"
#include "RedisManager.h"
#include "AsyncLogger.h"
#include "PacketHandler.h"
#include <cassert>
#include <iostream>
#include <cstdlib>
#include <algorithm>
#include <string>
#include <chrono>
#include <thread>
#define private public
#include "SyncWorker.cpp"
#undef private
std::atomic<uint64_t> GSessionIdAllocator{0};
AsyncLogger::AsyncLogger() {}
AsyncLogger::~AsyncLogger() {}
void AsyncLogger::Log(const std::string&) {}
void AsyncLogger::LogError(const std::string&) {}
void Acceptor::OnAcceptCompleted(AcceptOverlapped*) {}
PacketHandler& PacketHandler::GetInstance(){static PacketHandler h; return h;}
void PacketHandler::Handle(std::shared_ptr<Session>,char*,size_t){}
static unsigned port;
static int cap=0;
static std::atomic<int> calls=0;
static int LimitedSend(SOCKET s,LPWSABUF b,DWORD n,LPDWORD sent,DWORD flags,
    LPWSAOVERLAPPED ov,LPWSAOVERLAPPED_COMPLETION_ROUTINE f) {
    WSABUF slice=*b; assert(n==1);
    if(cap && slice.len>(unsigned)cap) slice.len=cap;
    ++calls;
    return WSASend(s,&slice,n,sent,flags,ov,f);
}
#define WSASend LimitedSend
#include "Session.cpp"
#undef WSASend
// Only replace the port of the original connection, keeping its flags.
#define mysql_real_connect(a,b,c,d,e,f,g,h) mysql_real_connect(a,b,c,d,e,port,g,h)
#include "Dbmanager.cpp"
#undef mysql_real_connect
static int network(int limit) {
    cap=limit; calls=0;
    SOCKET ls=socket(AF_INET,SOCK_STREAM,0);
    sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(ls,(sockaddr*)&a,sizeof(a))==0 && listen(ls,1)==0);
    int len=sizeof(a);assert(getsockname(ls,(sockaddr*)&a,&len)==0);
    SOCKET client=socket(AF_INET,SOCK_STREAM,0);
    assert(connect(client,(sockaddr*)&a,len)==0);
    SOCKET peer=accept(ls,nullptr,nullptr);
    closesocket(ls);
    DWORD timeout=800;setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof(timeout));
    IocpCore core;core.Init();
    assert(CreateIoCompletionPort((HANDLE)peer,core.GetHandle(),1,0));
    auto session=std::make_shared<Session>(peer);
    std::string expected,got;
    for(int count:{13,512,37}) {
        std::string data;
        for(int i=0;i<count;++i)data+=char((count+31*i)%251);
        expected+=data; session->PostSend(data.data(),data.size());
    }
    core.Start();
    while(got.size()<expected.size()) {
        char buf[1024];int n=recv(client,buf,sizeof(buf),0);
        if(n<=0)break;
        got.append(buf,n);
    }
    closesocket(client);
    std::cout<<"tcp cap="<<limit<<" bytes="<<got.size()<<"/"<<expected.size()
        <<" sends="<<calls<<" exact="<<(got==expected)<<std::endl;
    return got==expected;
}
static MYSQL* conn;
static void sql(const char* q){ if(mysql_query(conn,q)){std::cerr<<"DB setup/query failed: "<<mysql_errno(conn)<<std::endl;exit(8);}}
static int hp(){sql("SELECT hp FROM character_stat WHERE character_id=1");
    auto r=mysql_store_result(conn);auto row=mysql_fetch_row(r);int v=row?atoi(row[0]):-1;mysql_free_result(r);return v;}
int main(int argc,char** argv) {
    assert(argc==4);
    WSADATA ws;assert(WSAStartup(MAKEWORD(2,2),&ws)==0);
    int score=0;
    for(int n:{0,1,7,64,511})score+=network(n);
    port=atoi(argv[1]);int rp=atoi(argv[2]);assert(port>10000 && rp>10000);
    const char* pw=getenv("QA_TEST_PW");assert(pw&&*pw);
    std::string db=std::string("test_")+argv[3];
    assert(db=="test_before" || db=="test_after");
    conn=mysql_init(nullptr);assert(mysql_real_connect(conn,"127.0.0.1","root",pw,nullptr,port,nullptr,0));
    sql(("CREATE DATABASE "+db).c_str());sql(("USE "+db).c_str());
    sql("CREATE TABLE character_stat(character_id BIGINT PRIMARY KEY,level INT,hp_max INT,hp INT,mp_max INT,mp INT,is_alive INT,last_map_id INT)");
    sql("INSERT INTO character_stat(character_id,hp) VALUES(1,100)");
    auto& redis=RedisManager::GetInstance();redis.Init("127.0.0.1",rp);
    DBManager::GetInstance().Init("127.0.0.1","root",pw,db);
    auto redisTest=redisConnect("127.0.0.1",rp);assert(redisTest && !redisTest->err);
    auto pending=[&](){auto* r=(redisReply*)redisCommand(redisTest,"SISMEMBER dirty_characters 1");assert(r&&r->type==REDIS_REPLY_INTEGER);int n=(int)r->integer;freeReplyObject(r);return n;};
    auto& worker=SyncWorker::GetInstance();
    PKT_CharacterStat st{};st.character_id=1;st.hp=73;st.hp_max=100;st.level=1;st.is_alive=static_cast<Status>(1);
    sql("CREATE TRIGGER reject_write BEFORE UPDATE ON character_stat FOR EACH ROW SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT='test failure'");
    assert(redis.SetCharacterStat(1,st));worker.FlushAll();
    std::cout<<"rejected hp="<<hp()<<" pending="<<pending()<<std::endl;
    assert(hp()==100);
    sql("DROP TRIGGER reject_write");worker.FlushAll();
    std::cout<<"retry hp="<<hp()<<" pending="<<pending()<<std::endl;
    score+=(hp()==73 && !pending());
    st.hp=62;assert(redis.SetCharacterStat(1,st));worker.FlushAll();assert(hp()==62&&!pending());
    assert(redis.SetCharacterStat(1,st));worker.FlushAll();assert(hp()==62 && !pending());
    sql("DELETE FROM character_stat WHERE character_id=1");st.hp=49;assert(redis.SetCharacterStat(1,st));worker.FlushAll();
    std::cout<<"missing_row pending="<<pending()<<std::endl;
    sql("INSERT INTO character_stat(character_id,hp) VALUES(1,62)");worker.FlushAll();
    std::cout<<"row_returned hp="<<hp()<<" pending="<<pending()<<std::endl;
    score+=(hp()==49 && !pending());
#ifdef CHECK_FIXED
    st.hp=44;assert(redis.SetCharacterStat(1,st));
    assert(DBManager::GetInstance().UpdateCharacterStat(st));
    auto newer=st;newer.hp=31;assert(redis.SetCharacterStat(1,newer));
    assert(!redis.ConfirmSaved(1,st) && pending());
    worker.FlushAll();assert(hp()==31&&!pending());
    std::cout<<"stale_ack rejected=1 latest_hp="<<hp()<<" pending="<<pending()<<std::endl;
#endif
    std::cout<<"passed="<<score<<"/7 normal_and_repeat=ok"<<std::endl;
    redisFree(redisTest);mysql_close(conn);
#ifdef CHECK_FIXED
    return score==7?0:1;
#else
    return score==1?0:1;
#endif
}
