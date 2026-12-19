# RPG GAME SERVER PORTFOLIO 2026

[커밋 히스토리](#커밋-히스토리) · [4인 던전 동시 공격](docs/combat.md) · [송신·저장 재시도](docs/20261219-server-checks.md) · [캐릭터 조회 권한](docs/20261219-state-ownership.md)

## 사용 AI 모델
- **Local LLM**: Meta LLaMA 3.1 8B Instruct → Qwen 2.5 Coder 14B (업그레이드)
- **플랫폼**: LM Studio
- **운용 방식**: 외부 서버 전송 없는 완전 로컬 환경. 코드 유출 없음.

---

## 의존성 (Dependencies)
- Windows IOCP (ws2_32, mswsock)
- MySQL 8.0 C API (`libmysql.lib`)
- Redis (hiredis)
- Node.js (Express, mysql2, ioredis, winston)

---

## 커밋 히스토리

[전체 커밋 보기](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commits/release/) · [최근 던전 변경 내역](#4인-던전-동시-공격과-보상-정산)

### First commit
**2026-03-17**
- MySQL 기반 DB 스키마 및 구조 추가

### UPDATE
**2026-03-18**
- LLM 시스템 프롬프트 추가
- RAG 벡터 파일 (db_schema.txt) 추가

### UPDATE
**2026-03-22**
- IOCP 네트워크 엔진 구축 시작
- Session.h / Session.cpp 구현 (PostSend, RegisterSend, SendCompleted)
- IocpCore.h / IocpCore.cpp 구현 (워커 스레드 풀, GQCS 루프)
- SessionManager.h / SessionManager.cpp 구현 (싱글톤, shared_mutex)
- Packet.h 구현 (enum class + #pragma pack(1) DTO 구조체)

### UPDATE
**2026-03-23**
- AsyncLogger.h / AsyncLogger.cpp 구현 (비동기 로거, AI 에러 전송)
- Session 생성자 / 소멸자 / PostRecv 구현 완료
- RingBuffer.h / RingBuffer.cpp 구현 (패킷 조립용 링 버퍼)

### UPDATE
**2026-04-11**
- Acceptor.h / Acceptor.cpp 구현 (AcceptEx 기반 비동기 Accept)
- IocpCore.h 수정 (SetAcceptor, m_acceptor 추가)
- IO_TYPE에 ACCEPT 추가

### UPDATE
**2026-04-12**
- PacketHandler.h / PacketHandler.cpp 구현 (패킷 ID별 디스패처)
- DBManager.h / DBManager.cpp 구현 (MySQL 커넥션 풀 기반 CRUD)
- MySQL Connector/C++ 연동 완료
- LLM 모델 Qwen 2.5 Coder 14B로 업그레이드

### UPDATE
**2026-04-18**
- RedisManager.h/.cpp 구현 (hiredis 기반 Redis 캐시)
- SyncWorker.h/.cpp 구현 (Redis → MySQL 주기적 동기화)
- Redis(hiredis) 연동 완료

### UPDATE
**2026-04-19**
- Room.h/.cpp 구현 (던전 인스턴스)
- RoomManager.h/.cpp 구현 (룸 풀 관리)
- main.cpp 구현 (서버 진입점)
- IocpCore WorkerThreadMain() 완성 (RECV/SEND/ACCEPT 분기)
- C++ 코드 100% 완성

### UPDATE
**2026-04-29**
- node_server/ 폴더 구성 시작
- server.js / db.js / redis.js / constants.js 구현
- routes/character.js 구현 (캐릭터 조회 + 인벤토리)
- routes/auction.js 구현 (거래소 목록/상세)

### UPDATE
**2026-05-06**
- routes/admin.js 구현 (서버 상태 + 로그 조회)
- routes/ranking.js 구현 (레벨/경매 랭킹)
- Node.js 웹 서버 100% 완성

### UPDATE
**2026-05-07**
- README 및 계획서 업데이트

### UPDATE
**2026-05-26**
- DBManager: MySQL X DevAPI → MySQL C API(libmysql) 전환 (안정성 개선)
- AsyncLogger: 콘솔 출력 추가, AI 에러 전송 구조 완성
- Packethandler.cpp 인코딩 수정 (한글 로그 출력 정상화)
- Node.js: logger.js 모듈 분리 (server.js에서 로거 책임 분리)
- DB 더미 데이터 추가 (dummy_data.sql)
- 프로젝트 구조 재편 및 빌드 아티팩트 정리
- PacketHandler DB 연동 구현 (InsertCharacter / UpdateCharacterStat / InsertInventory / InsertAuction 호출)
- Packet.h 주석 인코딩 수정 (CP949 → UTF-8)
- PacketHandler char 배열 안전 처리 (strnlen 적용)

### UPDATE
**2026-05-27**
- 불필요한 주석 제거 (refactor)
- 버그 수정, 파이프라인 연결, 인코딩 정리

### UPDATE
**2026-05-28**
- 더미 클라이언트 추가 (1000 동시 접속 부하 테스트 시작)
- Acceptor listen backlog `SOMAXCONN`으로 확장, AcceptEx 사전 예약 64개로 증가
- 더미 클라이언트 콘솔 UTF-8 출력 설정
- 더미 클라이언트 배치 연결 스태거 추가 (50개씩 3ms 간격)
- `OnCharacterStat` IOCP 워커 블로킹 제거 — DB 직접 호출을 Redis 캐시 쓰기로 교체
- 더미 클라이언트 연결/전송 페이즈 분리 (`std::latch`)
- 10K 동시 접속 목표 달성 — 스레드 풀 클라이언트, AcceptEx 256개, RingBuffer 16KB
- `NOMINMAX` 추가 — Windows `max` 매크로와 `std::max` 충돌 해결
- 스태거 `sleep_for` → `sleep_until` 변경 — 배치 대기 시간 누적 버그 수정
- 아키텍처 다이어그램 및 스트레스 테스트 결과 문서화

### UPDATE
**2026-06-07**
- AsyncLogger: LLM → Discord 에러 파이프라인 구현 완료
- WinHTTP 기반 LM Studio(localhost:1234) 에러 분석 요청 (OpenAI 호환 API)
- Discord 웹훅 embed 전송 (WinHTTP HTTPS, 추가 DLL 없음)
- `m_aiQueue` 분리 — 에러 디스패치를 로거 스레드에서 처리, IOCP 워커 블로킹 제거
- 60초 쿨다운으로 에러 폭발 시 LLM 과호출 방지
- `Configure()` API 추가 — LLM 엔드포인트 / 웹훅 미설정 시 파이프라인 자동 비활성화

### UPDATE
**2026-06-09**
- 더미 클라이언트 행동 다양화 완료 (Phase 1)
- PKT_EnterRoom(1008) / PKT_LeaveRoom(1009) C++ 서버 추가
- RoomManager::GetOrCreateRoom(mapId) — double-checked locking으로 TOCTOU 해결
- 더미클라 5단계 시나리오: 캐릭터등록 → 스탯 → 룸입장 → 이동+아이템(30%) → 퇴장
- `g_bytesSent` atomic으로 실제 전송 바이트 정확 집계

### UPDATE
**2026-06-11**
- Phase 2 인증 서버 구현 완료 (JWT + bcrypt + Redis 세션)
  - `POST /auth/register` — bcrypt 해시 회원가입
  - `POST /auth/login` — JWT 발급 + Redis 세션 저장 (TTL 3600)
  - `POST /auth/logout` — Redis 세션 제거
  - `middleware/authMiddleware.js` — JWT 검증 + Redis 세션 존재 확인
  - `DB/users_table.sql` — users 테이블 추가
- Redis 세션 키 충돌 수정 — `session:` → `game_session:` / `auth_session:` 분리
- Node.js 에러 분석 LLM Anthropic API → 로컬 LM Studio 교체 (통일성)

### UPDATE
**2026-06-15**
- RingBuffer에서 패킷을 조립하기 전에 크기 상한을 검사하도록 변경 [`2d662eb`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/2d662ebd90a3ef9d9699f28964a467993b735e6d)
- SyncWorker가 Redis 전체를 탐색하던 방식을 변경된 캐릭터 ID만 조회하는 Dirty Set으로 교체 [`63c481d`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/63c481d9b05b39cecd4e6460b1843b5865df001b)

### UPDATE
**2026-06-25**
- RedisManager에 Dirty Set 처리를 반영하고 [클래스·시퀀스 다이어그램](architecture.md) 추가 [`827baa0`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/827baa07fa1dca20dce93311e03f84cee90a0e70)

### UPDATE
**2026-08-16**
- 로컬에서 더미 클라이언트 30,000개 연결 성공. 당시 클라이언트 평균 송신량 123,092 pkt/s를 [부하 시험 기록](#스트레스-테스트-결과-권한-검사-도입-전)에 반영 [`855f20f`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/855f20f18397b9902a345f73e2be93180938987b)
- 소스 파일 BOM 제거 및 Discord 알림 메시지 인코딩 수정 [`234fb87`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/234fb8727ca070b12851aa098a5b7b79012aa01f)

### UPDATE
**2026-09-03**
- node_modules 추적 해제 및 로그·개인 빌드 설정 제외 규칙 정리 [`6b4542a`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/6b4542a1deff0b52928c32ccf0e1c1177d7166af) [`4c7853b`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/4c7853b35d49f42fa6cd8365f8df42ad699caa40)
- C++20에서 AsyncLogger의 UTF-8 문자열 리터럴로 발생한 컴파일 오류 수정 [`1644600`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/164460055af32b99b104a28b2f593a94c3a93dc3)
- 패킷 조립과 송신에 쓰는 512바이트 버퍼를 PacketBufferPool에서 재사용하도록 변경 [`d10ac68`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/d10ac68daa07c5f1e28fd7e90d7fafdf6b0eb99a)

### 4인 던전 동시 공격과 보상 정산
**2026-12-20** · [`91706a7`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/91706a7dc8d3c1f5585f4573e498021bd4ffe3e0)

- **룸 관리** — 맵 번호와 방 번호를 분리하고 각 방의 정원을 4명으로 제한했다. 첫 공격이 들어온 방은 신규 입장 대상에서 제외했다. [입장·전투·퇴장 검증](docs/dungeon.md)
- **동시 공격** — 방 진행 번호를 공유하던 탓에 네 명의 첫 공격 중 한 건만 반영됐다. 캐릭터별 공격 번호를 따로 두고 100개 방에서 첫 공격을 다시 시험했다. 수정 전에는 400건 중 100건, 수정 후에는 세 차례 모두 400건이 반영됐다. [수정 전](docs/combat-before.txt) · [수정 후](docs/combat-3.txt)
- **중복 판정** — 8개 스레드에서 캐릭터마다 같은 공격을 두 번씩 요청했다. 1,000회 모두 각 캐릭터의 공격 한 건만 반영됐다. [시험 방법](docs/combat.md)
- **파티 보상** — 세 번째 캐릭터의 잔액 저장을 실패시켰을 때 지급 기록은 0건이었다. 재시도 후 네 명에게 각각 100토큰이 지급됐고 같은 요청을 다시 보내도 합계는 400토큰으로 유지됐다. [정산 기록](docs/combat-3.txt)
- **스탯 조회** — 클라이언트의 스탯 직접 쓰기를 차단하고 로그인한 계정이 소유한 캐릭터에 한해 30초짜리 일회용 조회권을 발급한다. [조회권 검증](docs/20261219-state-ownership.md)
- **부분 송신·저장 재시도** — 미송신 구간을 이어 보내고 MySQL 저장에 실패한 캐릭터는 다음 동기화까지 대기 목록에 남긴다. [수정 전후 비교](docs/20261219-server-checks.md) · [회귀 검사 7건](docs/combat-regression.txt)

12월 19일 송신·저장 시험에서 사용한 로컬 기준 버전 `d8c8edc`와 같은 소스는 공개 커밋 [`d10ac68`](https://github.com/Sewqp/RPG_Game_Server_Portfolio-2026/commit/d10ac68daa07c5f1e28fd7e90d7fafdf6b0eb99a)에서 확인할 수 있다.

---

## 시스템 아키텍처

```
┌─────────────────────────────────────────────────────────────┐
│                     Game Clients                            │
│          (더미 클라이언트 10,000 동시 접속)                  │
└──────────────────────┬──────────────────────────────────────┘
                       │ TCP :9000
                       ▼
┌─────────────────────────────────────────────────────────────┐
│                C++ IOCP Game Server                         │
│                                                             │
│  Acceptor                                                   │
│  └─ AcceptEx × 256 (비동기 다중 Accept)                     │
│                                                             │
│  IocpCore                                                   │
│  └─ IOCP completion threads                                 │
│       ├─ ACCEPT  → Session 생성 & IOCP 등록                 │
│       ├─ RECV    → QueueReceive (최대 4,096건)              │
│       │            → 처리 스레드 4개 → RingBuffer           │
│       └─ SEND    → 송신 큐 처리                             │
│                                                             │
│  PacketHandler                                              │
│  ├─ OnStatQuery → 일회용 조회권 검증 → 스탯 조회            │
│  └─ OnDungeon → RoomManager → 전투 및 보상 정산             │
│                                                             │
│  SyncWorker  (30초 주기)                                    │
│  └─ Redis SMEMBERS → DBManager::UpdateCharacterStat         │
└───────────┬────────────────────────┬────────────────────────┘
            │                        │
            ▼                        ▼
    ┌───────────────┐       ┌────────────────┐
    │     Redis     │       │     MySQL      │
    │  (Write Cache)│──────▶│  (Persistent) │
    │  캐릭터 스탯  │ Flush │  game_server  │
    │  세션 정보    │       │  _schema       │
    └───────┬───────┘       └───────┬────────┘
            │                       │
            └──────────┬────────────┘
                       │
                       ▼
┌─────────────────────────────────────────────────────────────┐
│              Node.js Admin Server  :3000                    │
│                                                             │
│  GET  /character/:id        캐릭터 + 인벤토리 조회          │
│  GET  /auction              거래소 목록                     │
│  GET  /ranking/level        레벨 랭킹                       │
│  GET  /admin/status         서버 상태 (동접, 세션 수)       │
│  GET  /admin/logs           서버 로그 조회                  │
└─────────────────────────────────────────────────────────────┘
```

---

## 4인 던전과 클리어 보상

현재 버전은 방 진행도와 개인 공격 번호를 분리한다. 1012 입력과 1014 응답 규격이 바뀌었다. [동시 공격과 커밋 오류 검증](docs/combat.md)에서 현재 규격과 재현 방법을 확인할 수 있다.

맵과 방 번호를 분리하고 입장, 경비병과 보스 전투, 파티 보상 정산, 퇴장을 연결했다. 새 보상 테이블과 퇴장 패킷의 방 번호가 필요하다. [초기 버전 시험 기록](docs/dungeon.md)에 수정 전 재현과 6계정 TCP 시험, 저장 실패 후 재시도 결과를 정리했다. 아래의 과거 부하 기록은 던전 시험과 별개다.

## 캐릭터 상태 조회와 저장 (2026-12-19)

게임 클라이언트는 HP 등 스탯을 직접 저장할 수 없다. 로그인한 계정이 소유한 캐릭터를 대상으로 30초짜리 일회용 조회권을 발급한다. 계정 매핑, 패킷 규격과 시험 절차는 [상태 조회 및 저장 권한](docs/20261219-state-ownership.md)에 기록했다. 기존 사용자는 DB/character_owner.sql 적용 및 검증된 계정 연결이 필요하다. 이전 더미의 1003 쓰기 요청은 거부된다.

- [부분 송신 및 저장 재시도](docs/20261219-server-checks.md)
- [동시 조회와 실제 30초 주기 재시도 결과](docs/stat-auth-1.txt)

## 스트레스 테스트 결과 (권한 검사 도입 전)

더미 클라이언트 (`dummy_client/`) — C++ TCP 클라이언트, PKT_CharacterStat 패킷 사용

| 항목 | 결과 |
|------|------|
| 동시 접속 | **30,000 / 30,000 (성공률 100%)** |
| 총 패킷 송신 | 1,320,782 |
| 클라이언트 평균 송신량 | **123,092 pkt/s** |
| 전송 데이터 | 51,845 KB |
| 소요 시간 | 10.73초 |
| 실패 / 송신 오류 | 0건 |

> 로컬루프백(127.0.0.1) 환경 기준. `send()`는 커널 송신 버퍼 기록 시점 기준. 수신·처리 완료나 DB 반영을 확인한 서버 처리량은 아니다.

**테스트 과정에서 발견 및 수정한 버그:**

1. `listen(backlog=10)` → `SOMAXCONN` — TCP 큐 부족으로 SYN 드롭
2. `OnCharacterStat`에서 MySQL 동기 호출 → IOCP 워커 스레드 전체 블로킹
3. RECV / AcceptEx 완료 이벤트 경합 → `std::latch`로 연결·전송 페이즈 분리
4. 1스레드=1소켓 구조 → 스레드 풀 32개로 전환 (1K → 10K 확장)
5. `sleep_for` 누적 버그 → `sleep_until` 절대시각 기준으로 수정 (95초 → 3.8초)

---

## 프로젝트 구조

```
C++ 게임 서버 (IOCP)
├── Packet.h                ✅ 완성
├── AsyncLogger.h/.cpp      ✅ 완성
├── IocpCore.h/.cpp         ✅ 완성
├── Session.h/.cpp          ✅ 완성
├── SessionManager.h/.cpp   ✅ 완성
├── RingBuffer.h/.cpp       ✅ 완성
├── PacketBufferPool.h/.cpp ✅ 완성
├── Acceptor.h/.cpp         ✅ 완성
├── PacketHandler.h/.cpp    ✅ 완성
├── DBManager.h/.cpp        ✅ 완성
├── RedisManager.h/.cpp     ✅ 완성
├── SyncWorker.h/.cpp       ✅ 완성
├── Room.h/.cpp             ✅ 완성
├── RoomManager.h/.cpp      ✅ 완성
└── main.cpp                ✅ 완성

Node.js 웹 서버
├── server.js               ✅ 완성
├── db.js                   ✅ 완성
├── redis.js                ✅ 완성
├── constants.js            ✅ 완성
├── middleware/
│   └── authMiddleware.js   ✅ 완성
└── routes/
    ├── auth.js             ✅ 완성
    ├── character.js        ✅ 완성
    ├── auction.js          ✅ 완성
    ├── admin.js            ✅ 완성
    └── ranking.js          ✅ 완성
```

[서버 코드](game_server/) · [테스트 코드](tests/) · [검증 기록](docs/)

---

## 완료된 작업
- [x] 더미 클라이언트 제작 (C++ 스레드 풀 기반)
- [x] 10,000명 동시 접속 테스트 — 성공률 100%, 259,336 pkt/s
- [x] LLM → Discord 에러 파이프라인 (AsyncLogger, WinHTTP)
- [x] 더미 클라이언트 행동 다양화 — 5단계 시나리오, PKT_EnterRoom/LeaveRoom
- [x] 인증 서버 구축 (JWT + bcrypt + Redis 세션, users 테이블)
- [x] 30,000명 동시 접속 테스트 — 성공률 100%, 클라이언트 송신량 123,092 pkt/s
- [x] 패킷 조립·송신 버퍼 풀 적용
- [x] 부분 송신 처리 및 MySQL 저장 실패 재시도
- [x] 캐릭터 조회 권한 검사와 4인 던전 동시 공격·보상 정산 검증

---

## AI 파이프라인 구조

### 개발 파이프라인 (코드 생성)
```
[Qwen 2.5 Coder 14B — 로컬 폐쇄망]
        ↓
system_prom.txt (코딩 규칙 강제)
        +
vector/db_schema.txt (DB 컨텍스트)
        ↓
C++ / Node.js 코드 생성
        ↓
코드 리뷰 & 버그 수정
        ↓
프로젝트 반영
```

### 런타임 에러 파이프라인
```
게임 서버 에러 발생
        ↓
AsyncLogger::LogError()
        ↓ (m_aiQueue — 로거 스레드, IOCP 워커 블로킹 없음)
SendToAI() — WinHTTP POST → LM Studio localhost:1234
        ↓
LLM 원인 분석 + 해결 방법 생성
        ↓
SendToDiscord() — WinHTTP HTTPS → Discord 웹훅
        ↓
Discord 채널에 에러 embed 알람
```
