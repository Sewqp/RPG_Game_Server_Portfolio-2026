#include "DBManager.h"
#include "AsyncLogger.h"
#include <cstring>

// ---------------------------------------------------------------
// 싱글톤 & 생명주기
// ---------------------------------------------------------------

DBManager& DBManager::GetInstance() {
    static DBManager instance;
    return instance;
}

DBManager::~DBManager() {
    for (auto* conn : m_connectionPool)
        if(conn) mysql_close(conn);
    m_connectionPool.clear();
    mysql_library_end();
}

void DBManager::Init(const std::string& host, const std::string& user,
    const std::string& password, const std::string& schema) {
    m_host = host; m_user = user; m_password = password; m_schema = schema;

    mysql_library_init(0, nullptr, nullptr);

    for (int i = 0; i < CONNECTION_POOL_SIZE; ++i) {
        MYSQL* conn=OpenConnection();
        if(!conn) return;
        m_connectionPool.push_back(conn);
    }
    AsyncLogger::GetInstance().Log("DBManager 초기화 완료");
}

MYSQL* DBManager::OpenConnection() {
    MYSQL* conn=mysql_init(nullptr);
    if(!conn) return nullptr;
    unsigned seconds=5;
    mysql_options(conn,MYSQL_OPT_CONNECT_TIMEOUT,&seconds);
    if(!mysql_real_connect(conn,m_host.c_str(),m_user.c_str(),m_password.c_str(),
            m_schema.c_str(),3306,nullptr,CLIENT_FOUND_ROWS) ||
            mysql_set_character_set(conn,"utf8mb4")!=0){
        AsyncLogger::GetInstance().LogError("MySQL 연결 실패: "+std::string(mysql_error(conn)));
        mysql_close(conn);
        return nullptr;
    }
    return conn;
}

MYSQL* DBManager::GetConnection() {
    std::unique_lock<std::mutex> lock(m_poolLock);
    if (!m_poolCondition.wait_for(lock, std::chrono::seconds(5),
            [this] { return !m_connectionPool.empty(); })) {
        AsyncLogger::GetInstance().LogError("DBManager 커넥션 획득 타임아웃 (5초)");
        return nullptr;
    }
    if(!m_connectionPool.back()){
        for(auto& candidate:m_connectionPool) if(candidate){
            std::swap(candidate,m_connectionPool.back());
            break;
        }
    }
    auto* conn = m_connectionPool.back();
    m_connectionPool.pop_back();
    lock.unlock();
    // 폐기한 연결의 슬롯은 다음 대여 시 복구한다. 재연결 도중 풀 잠금은 잡지 않는다.
    if(!conn){
        conn=OpenConnection();
        if(!conn) ReturnConnection(nullptr);
    }
    return conn;
}

void DBManager::ReturnConnection(MYSQL* conn) {
    {
        std::lock_guard<std::mutex> lock(m_poolLock);
        m_connectionPool.push_back(conn);
    }
    m_poolCondition.notify_one();
}

// ---------------------------------------------------------------
// 캐릭터
// ---------------------------------------------------------------

bool DBManager::InsertCharacter(const PKT_Character& pkt) {
    MYSQL* conn = GetConnection();
    if (!conn) return false;

    const char* sql =
        "INSERT INTO `character` "
        "(character_id, adventure_id, guild_id, job_code, nickname, state_code, created_at, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, NOW(), NOW())";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt || mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql))) {
        AsyncLogger::GetInstance().LogError("캐릭터 삽입 준비 실패");
        if (stmt) mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    uint64_t char_id  = pkt.character_id;
    uint64_t adv_id   = pkt.adventure_id;
    uint64_t guild_id = pkt.guild_id;
    uint32_t job      = static_cast<uint32_t>(pkt.job_code);
    uint32_t state    = static_cast<uint32_t>(pkt.state_code);
    unsigned long nick_len = (unsigned long)strlen(pkt.nickname);

    MYSQL_BIND b[6];
    memset(b, 0, sizeof(b));
    b[0].buffer_type = MYSQL_TYPE_LONGLONG; b[0].buffer = &char_id;  b[0].is_unsigned = 1;
    b[1].buffer_type = MYSQL_TYPE_LONGLONG; b[1].buffer = &adv_id;   b[1].is_unsigned = 1;
    b[2].buffer_type = MYSQL_TYPE_LONGLONG; b[2].buffer = &guild_id; b[2].is_unsigned = 1;
    b[3].buffer_type = MYSQL_TYPE_LONG;     b[3].buffer = &job;      b[3].is_unsigned = 1;
    b[4].buffer_type = MYSQL_TYPE_STRING;   b[4].buffer = (void*)pkt.nickname;
    b[4].buffer_length = sizeof(pkt.nickname); b[4].length = &nick_len;
    b[5].buffer_type = MYSQL_TYPE_LONG;     b[5].buffer = &state;    b[5].is_unsigned = 1;

    bool ok = (mysql_stmt_bind_param(stmt, b) == 0 && mysql_stmt_execute(stmt) == 0);
    if (!ok)
        AsyncLogger::GetInstance().LogError(
            "캐릭터 삽입 실패: " + std::string(mysql_stmt_error(stmt)));

    mysql_stmt_close(stmt);
    ReturnConnection(conn);
    return ok;
}

bool DBManager::UpdateCharacterStat(const PKT_CharacterStat& pkt) {
    if (!ValidCharacterStat(pkt.character_id, pkt)) return false;
    MYSQL* conn = GetConnection();
    if (!conn) return false;

    const char* sql =
        "UPDATE character_stat "
        "SET level=?, hp_max=?, hp=?, mp_max=?, mp=?, is_alive=?, last_map_id=? "
        "WHERE character_id=?";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt || mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql))) {
        if (stmt) mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    uint32_t level    = pkt.level;
    uint32_t hp_max   = pkt.hp_max;
    uint32_t hp       = pkt.hp;
    uint32_t mp_max   = pkt.mp_max;
    uint32_t mp       = pkt.mp;
    uint8_t  is_alive = static_cast<uint8_t>(pkt.is_alive);
    uint32_t last_map = pkt.last_map_id;
    uint64_t char_id  = pkt.character_id;

    MYSQL_BIND b[8];
    memset(b, 0, sizeof(b));
    b[0].buffer_type = MYSQL_TYPE_LONG;     b[0].buffer = &level;    b[0].is_unsigned = 1;
    b[1].buffer_type = MYSQL_TYPE_LONG;     b[1].buffer = &hp_max;   b[1].is_unsigned = 1;
    b[2].buffer_type = MYSQL_TYPE_LONG;     b[2].buffer = &hp;       b[2].is_unsigned = 1;
    b[3].buffer_type = MYSQL_TYPE_LONG;     b[3].buffer = &mp_max;   b[3].is_unsigned = 1;
    b[4].buffer_type = MYSQL_TYPE_LONG;     b[4].buffer = &mp;       b[4].is_unsigned = 1;
    b[5].buffer_type = MYSQL_TYPE_TINY;     b[5].buffer = &is_alive; b[5].is_unsigned = 1;
    b[6].buffer_type = MYSQL_TYPE_LONG;     b[6].buffer = &last_map; b[6].is_unsigned = 1;
    b[7].buffer_type = MYSQL_TYPE_LONGLONG; b[7].buffer = &char_id;  b[7].is_unsigned = 1;

    bool ok = (mysql_stmt_bind_param(stmt, b) == 0 && mysql_stmt_execute(stmt) == 0);
    if (ok && mysql_stmt_affected_rows(stmt) != 1) ok = false;
    if (!ok)
        AsyncLogger::GetInstance().LogError(
            "캐릭터 스탯 업데이트 실패: " + std::string(mysql_stmt_error(stmt)));

    mysql_stmt_close(stmt);
    ReturnConnection(conn);
    return ok;
}

bool DBManager::SelectCharacter(uint64_t characterId, PKT_Character& outPkt) {
    MYSQL* conn = GetConnection();
    if (!conn) return false;

    const char* sql =
        "SELECT character_id, adventure_id, guild_id, job_code, nickname, "
        "state_code, created_at, updated_at "
        "FROM `character` WHERE character_id=?";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt || mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql))) {
        if (stmt) mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    MYSQL_BIND in_b[1];
    memset(in_b, 0, sizeof(in_b));
    in_b[0].buffer_type = MYSQL_TYPE_LONGLONG;
    in_b[0].buffer      = &characterId;
    in_b[0].is_unsigned  = 1;
    mysql_stmt_bind_param(stmt, in_b);

    if (mysql_stmt_execute(stmt) || mysql_stmt_store_result(stmt)) {
        AsyncLogger::GetInstance().LogError(
            "캐릭터 조회 실패: " + std::string(mysql_stmt_error(stmt)));
        mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    uint64_t char_id = 0, adv_id = 0, guild_id = 0;
    uint32_t job = 0, state = 0;
    char     nickname[31]   = {};
    char     created_at[20] = {};
    char     updated_at[20] = {};
    unsigned long nick_len = 0, ca_len = 0, ua_len = 0;
    bool     guild_null = false;

    MYSQL_BIND out_b[8];
    memset(out_b, 0, sizeof(out_b));
    out_b[0].buffer_type = MYSQL_TYPE_LONGLONG; out_b[0].buffer = &char_id;    out_b[0].is_unsigned = 1;
    out_b[1].buffer_type = MYSQL_TYPE_LONGLONG; out_b[1].buffer = &adv_id;     out_b[1].is_unsigned = 1;
    out_b[2].buffer_type = MYSQL_TYPE_LONGLONG; out_b[2].buffer = &guild_id;   out_b[2].is_unsigned = 1;
    out_b[2].is_null     = &guild_null;
    out_b[3].buffer_type = MYSQL_TYPE_LONG;     out_b[3].buffer = &job;        out_b[3].is_unsigned = 1;
    out_b[4].buffer_type = MYSQL_TYPE_STRING;   out_b[4].buffer = nickname;
    out_b[4].buffer_length = sizeof(nickname);  out_b[4].length = &nick_len;
    out_b[5].buffer_type = MYSQL_TYPE_LONG;     out_b[5].buffer = &state;      out_b[5].is_unsigned = 1;
    out_b[6].buffer_type = MYSQL_TYPE_STRING;   out_b[6].buffer = created_at;
    out_b[6].buffer_length = sizeof(created_at); out_b[6].length = &ca_len;
    out_b[7].buffer_type = MYSQL_TYPE_STRING;   out_b[7].buffer = updated_at;
    out_b[7].buffer_length = sizeof(updated_at); out_b[7].length = &ua_len;

    mysql_stmt_bind_result(stmt, out_b);

    int ret = mysql_stmt_fetch(stmt);
    if (ret != 0 && ret != MYSQL_DATA_TRUNCATED) {
        mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    outPkt.character_id = char_id;
    outPkt.adventure_id = adv_id;
    outPkt.guild_id     = guild_null ? 0 : guild_id;
    outPkt.job_code     = static_cast<JobCode>(job);
    strncpy_s(outPkt.nickname, nickname, _TRUNCATE);
    outPkt.state_code   = static_cast<CharacterState>(state);
    strncpy_s(outPkt.created_at, created_at, _TRUNCATE);
    strncpy_s(outPkt.updated_at, updated_at, _TRUNCATE);

    mysql_stmt_close(stmt);
    ReturnConnection(conn);
    return true;
}

// ---------------------------------------------------------------
// 인벤토리
// ---------------------------------------------------------------

bool DBManager::InsertInventory(const PKT_Inventory& pkt) {
    MYSQL* conn = GetConnection();
    if (!conn) return false;

    const char* sql =
        "INSERT INTO inventory (character_id, tab_type, slot_index, item_instance_id) "
        "VALUES (?, ?, ?, ?)";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt || mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql))) {
        if (stmt) mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    uint64_t char_id = pkt.character_id;
    uint8_t  tab     = static_cast<uint8_t>(pkt.tab_type);
    uint32_t slot    = pkt.slot_index;
    uint64_t item_id = pkt.item_instance_id;

    MYSQL_BIND b[4];
    memset(b, 0, sizeof(b));
    b[0].buffer_type = MYSQL_TYPE_LONGLONG; b[0].buffer = &char_id; b[0].is_unsigned = 1;
    b[1].buffer_type = MYSQL_TYPE_TINY;     b[1].buffer = &tab;     b[1].is_unsigned = 1;
    b[2].buffer_type = MYSQL_TYPE_LONG;     b[2].buffer = &slot;    b[2].is_unsigned = 1;
    b[3].buffer_type = MYSQL_TYPE_LONGLONG; b[3].buffer = &item_id; b[3].is_unsigned = 1;

    bool ok = (mysql_stmt_bind_param(stmt, b) == 0 && mysql_stmt_execute(stmt) == 0);
    if (!ok)
        AsyncLogger::GetInstance().LogError(
            "인벤토리 삽입 실패: " + std::string(mysql_stmt_error(stmt)));

    mysql_stmt_close(stmt);
    ReturnConnection(conn);
    return ok;
}

bool DBManager::SelectInventory(uint64_t characterId, std::vector<PKT_Inventory>& outList) {
    MYSQL* conn = GetConnection();
    if (!conn) return false;

    const char* sql =
        "SELECT character_id, tab_type, slot_index, item_instance_id "
        "FROM inventory WHERE character_id=?";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt || mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql))) {
        if (stmt) mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    MYSQL_BIND in_b[1];
    memset(in_b, 0, sizeof(in_b));
    in_b[0].buffer_type = MYSQL_TYPE_LONGLONG;
    in_b[0].buffer      = &characterId;
    in_b[0].is_unsigned  = 1;
    mysql_stmt_bind_param(stmt, in_b);

    if (mysql_stmt_execute(stmt) || mysql_stmt_store_result(stmt)) {
        AsyncLogger::GetInstance().LogError(
            "인벤토리 조회 실패: " + std::string(mysql_stmt_error(stmt)));
        mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    uint64_t char_id = 0, item_id = 0;
    uint8_t  tab  = 0;
    uint32_t slot = 0;

    MYSQL_BIND out_b[4];
    memset(out_b, 0, sizeof(out_b));
    out_b[0].buffer_type = MYSQL_TYPE_LONGLONG; out_b[0].buffer = &char_id; out_b[0].is_unsigned = 1;
    out_b[1].buffer_type = MYSQL_TYPE_TINY;     out_b[1].buffer = &tab;     out_b[1].is_unsigned = 1;
    out_b[2].buffer_type = MYSQL_TYPE_LONG;     out_b[2].buffer = &slot;    out_b[2].is_unsigned = 1;
    out_b[3].buffer_type = MYSQL_TYPE_LONGLONG; out_b[3].buffer = &item_id; out_b[3].is_unsigned = 1;

    mysql_stmt_bind_result(stmt, out_b);

    while (true) {
        int ret = mysql_stmt_fetch(stmt);
        if (ret == MYSQL_NO_DATA) break;
        if (ret != 0 && ret != MYSQL_DATA_TRUNCATED) break;

        PKT_Inventory inv{};
        inv.character_id     = char_id;
        inv.tab_type         = static_cast<TabType>(tab);
        inv.slot_index       = slot;
        inv.item_instance_id = item_id;
        outList.push_back(inv);
    }

    mysql_stmt_close(stmt);
    ReturnConnection(conn);
    return true;
}

// ---------------------------------------------------------------
// 거래소
// ---------------------------------------------------------------

bool DBManager::InsertAuction(const PKT_Auction& pkt) {
    MYSQL* conn = GetConnection();
    if (!conn) return false;

    const char* sql =
        "INSERT INTO auction "
        "(auction_id, seller_id, item_instance_id, price, trade_status, created_at, expired_at) "
        "VALUES (?, ?, ?, ?, ?, NOW(), ?)";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt || mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql))) {
        if (stmt) mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    uint64_t auction_id = pkt.auction_id;
    uint64_t seller_id  = pkt.seller_id;
    uint64_t item_id    = pkt.item_instance_id;
    uint32_t price      = pkt.price;
    uint8_t  status     = static_cast<uint8_t>(pkt.trade_status);
    unsigned long ea_len = (unsigned long)strlen(pkt.expired_at);

    MYSQL_BIND b[6];
    memset(b, 0, sizeof(b));
    b[0].buffer_type = MYSQL_TYPE_LONGLONG; b[0].buffer = &auction_id; b[0].is_unsigned = 1;
    b[1].buffer_type = MYSQL_TYPE_LONGLONG; b[1].buffer = &seller_id;  b[1].is_unsigned = 1;
    b[2].buffer_type = MYSQL_TYPE_LONGLONG; b[2].buffer = &item_id;    b[2].is_unsigned = 1;
    b[3].buffer_type = MYSQL_TYPE_LONG;     b[3].buffer = &price;      b[3].is_unsigned = 1;
    b[4].buffer_type = MYSQL_TYPE_TINY;     b[4].buffer = &status;     b[4].is_unsigned = 1;
    b[5].buffer_type = MYSQL_TYPE_STRING;   b[5].buffer = (void*)pkt.expired_at;
    b[5].buffer_length = sizeof(pkt.expired_at); b[5].length = &ea_len;

    bool ok = (mysql_stmt_bind_param(stmt, b) == 0 && mysql_stmt_execute(stmt) == 0);
    if (!ok)
        AsyncLogger::GetInstance().LogError(
            "거래소 등록 실패: " + std::string(mysql_stmt_error(stmt)));

    mysql_stmt_close(stmt);
    ReturnConnection(conn);
    return ok;
}

bool DBManager::UpdateAuctionStatus(uint64_t auctionId, TradeStatus status) {
    MYSQL* conn = GetConnection();
    if (!conn) return false;

    const char* sql = "UPDATE auction SET trade_status=? WHERE auction_id=?";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt || mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql))) {
        if (stmt) mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    uint8_t  s   = static_cast<uint8_t>(status);

    MYSQL_BIND b[2];
    memset(b, 0, sizeof(b));
    b[0].buffer_type = MYSQL_TYPE_TINY;     b[0].buffer = &s;         b[0].is_unsigned = 1;
    b[1].buffer_type = MYSQL_TYPE_LONGLONG; b[1].buffer = &auctionId; b[1].is_unsigned = 1;

    bool ok = (mysql_stmt_bind_param(stmt, b) == 0 && mysql_stmt_execute(stmt) == 0);
    if (!ok)
        AsyncLogger::GetInstance().LogError(
            "거래소 상태 업데이트 실패: " + std::string(mysql_stmt_error(stmt)));

    mysql_stmt_close(stmt);
    ReturnConnection(conn);
    return ok;
}

bool DBManager::SelectAuction(uint64_t auctionId, PKT_Auction& outPkt) {
    MYSQL* conn = GetConnection();
    if (!conn) return false;

    const char* sql =
        "SELECT auction_id, seller_id, item_instance_id, price, trade_status, "
        "created_at, expired_at "
        "FROM auction WHERE auction_id=?";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt || mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql))) {
        if (stmt) mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    MYSQL_BIND in_b[1];
    memset(in_b, 0, sizeof(in_b));
    in_b[0].buffer_type = MYSQL_TYPE_LONGLONG;
    in_b[0].buffer      = &auctionId;
    in_b[0].is_unsigned  = 1;
    mysql_stmt_bind_param(stmt, in_b);

    if (mysql_stmt_execute(stmt) || mysql_stmt_store_result(stmt)) {
        AsyncLogger::GetInstance().LogError(
            "거래소 조회 실패: " + std::string(mysql_stmt_error(stmt)));
        mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    uint64_t auction_id = 0, seller_id = 0, item_id = 0;
    uint32_t price  = 0;
    uint8_t  status = 0;
    char     created_at[20] = {};
    char     expired_at[20] = {};
    unsigned long ca_len = 0, ea_len = 0;

    MYSQL_BIND out_b[7];
    memset(out_b, 0, sizeof(out_b));
    out_b[0].buffer_type = MYSQL_TYPE_LONGLONG; out_b[0].buffer = &auction_id; out_b[0].is_unsigned = 1;
    out_b[1].buffer_type = MYSQL_TYPE_LONGLONG; out_b[1].buffer = &seller_id;  out_b[1].is_unsigned = 1;
    out_b[2].buffer_type = MYSQL_TYPE_LONGLONG; out_b[2].buffer = &item_id;    out_b[2].is_unsigned = 1;
    out_b[3].buffer_type = MYSQL_TYPE_LONG;     out_b[3].buffer = &price;      out_b[3].is_unsigned = 1;
    out_b[4].buffer_type = MYSQL_TYPE_TINY;     out_b[4].buffer = &status;     out_b[4].is_unsigned = 1;
    out_b[5].buffer_type = MYSQL_TYPE_STRING;   out_b[5].buffer = created_at;
    out_b[5].buffer_length = sizeof(created_at); out_b[5].length = &ca_len;
    out_b[6].buffer_type = MYSQL_TYPE_STRING;   out_b[6].buffer = expired_at;
    out_b[6].buffer_length = sizeof(expired_at); out_b[6].length = &ea_len;

    mysql_stmt_bind_result(stmt, out_b);

    int ret = mysql_stmt_fetch(stmt);
    if (ret != 0 && ret != MYSQL_DATA_TRUNCATED) {
        mysql_stmt_close(stmt);
        ReturnConnection(conn);
        return false;
    }

    outPkt.auction_id       = auction_id;
    outPkt.seller_id        = seller_id;
    outPkt.item_instance_id = item_id;
    outPkt.price            = price;
    outPkt.trade_status     = static_cast<TradeStatus>(status);
    strncpy_s(outPkt.created_at, created_at, _TRUNCATE);
    strncpy_s(outPkt.expired_at, expired_at, _TRUNCATE);

    mysql_stmt_close(stmt);
    ReturnConnection(conn);
    return true;
}

// 소유권이 바뀌었거나 삭제된 행은 다음 조회부터 거절한다.
bool DBManager::LoadOwnedStat(uint64_t user, uint64_t character, PKT_CharacterStat& out) {
    if (!user || !character) return false;
    MYSQL* conn = GetConnection();
    if (!conn) return false;
    auto* stmt = mysql_stmt_init(conn);
    constexpr char sql[] =
        "SELECT s.level,s.hp_max,s.hp,s.mp_max,s.mp,s.is_alive,s.last_map_id "
        "FROM character_owner o JOIN character_stat s ON s.character_id=o.character_id "
        "WHERE o.user_id=? AND o.character_id=?";
    MYSQL_BIND in[2]{}, values[7]{};
    uint32_t cols[7]{};
    bool nulls[7]{};
    for (int i=0; i<2; ++i) {
        in[i].buffer_type=MYSQL_TYPE_LONGLONG;
        in[i].is_unsigned=true;
        in[i].buffer=i ? &character : &user;
    }
    for (int i=0; i<7; ++i) {
        values[i].buffer_type=MYSQL_TYPE_LONG;
        values[i].is_unsigned=true;
        values[i].buffer=&cols[i];
        values[i].is_null=&nulls[i];
    }
    bool ok=stmt && !mysql_stmt_prepare(stmt,sql,sizeof(sql)-1) &&
        !mysql_stmt_bind_param(stmt,in) && !mysql_stmt_execute(stmt) &&
        !mysql_stmt_bind_result(stmt,values) && !mysql_stmt_fetch(stmt);
    if (stmt) mysql_stmt_close(stmt);
    ReturnConnection(conn);
    for (bool missing : nulls) if (missing) return false;
    if (!ok || cols[5]>1) return false;
    out={{sizeof(PKT_CharacterStat),PacketID::CHARACTER_STAT_INFO}, character,
         cols[0],cols[1],cols[2],cols[3],cols[4],static_cast<Status>(cols[5]),cols[6]};
    return ValidCharacterStat(character,out);
}

namespace {
struct DungeonStatement {
    MYSQL_STMT* stmt;
    explicit DungeonStatement(MYSQL* db,const char* query) : stmt(mysql_stmt_init(db)) {
        if(stmt && mysql_stmt_prepare(stmt,query,static_cast<unsigned long>(strlen(query)))){
            mysql_stmt_close(stmt);
            stmt=nullptr;
        }
    }
    ~DungeonStatement(){ if(stmt) mysql_stmt_close(stmt); }
    bool Execute(MYSQL_BIND* params) {
        return stmt && !mysql_stmt_bind_param(stmt,params) && !mysql_stmt_execute(stmt);
    }
    bool Owned(MYSQL_BIND* params) {
        if(!Execute(params) || mysql_stmt_store_result(stmt)) return false;
        const bool found=mysql_stmt_num_rows(stmt)==1;
        mysql_stmt_free_result(stmt);
        return found;
    }
};
MYSQL_BIND DungeonParam(void* value,enum_field_types type){
    MYSQL_BIND bind{};
    bind.buffer=value;
    bind.buffer_type=type;
    bind.is_unsigned=true;
    return bind;
}
}

bool DBManager::GrantDungeon(const std::string& run,uint32_t map,
    const std::vector<std::pair<uint64_t,uint64_t>>& party,uint32_t tokens) {
    if(run.size()!=32 || !tokens || party.empty()) return false;
    MYSQL* conn=GetConnection();
    if(!conn) return false;
    bool ok=!mysql_query(conn,"START TRANSACTION");
    if(ok){
        DungeonStatement owner(conn,
            "SELECT 1 FROM character_owner WHERE character_id=? AND user_id=? FOR UPDATE");
        DungeonStatement receipt(conn,
            "INSERT INTO dungeon_receipt(run_id,character_id,map_id,tokens) VALUES(UNHEX(?),?,?,?)");
        DungeonStatement paid(conn,
            "SELECT 1 FROM dungeon_receipt WHERE run_id=UNHEX(?) AND character_id=? AND map_id=? AND tokens=?");
        DungeonStatement credit(conn,
            "INSERT INTO dungeon_wallet(character_id,tokens) VALUES(?,?) "
            "ON DUPLICATE KEY UPDATE tokens=tokens+?");
        for(auto [character,user]:party) {
            MYSQL_BIND ids[]={DungeonParam(&character,MYSQL_TYPE_LONGLONG),DungeonParam(&user,MYSQL_TYPE_LONGLONG)};
            if(!owner.Owned(ids)){ok=false;break;}
            MYSQL_BIND line[4]{};
            line[0].buffer_type=MYSQL_TYPE_STRING;
            line[0].buffer=const_cast<char*>(run.data());
            line[0].buffer_length=32;
            line[1]=ids[0];
            line[2]=DungeonParam(&map,MYSQL_TYPE_LONG);
            line[3]=DungeonParam(&tokens,MYSQL_TYPE_LONG);
            if(!receipt.Execute(line)){
                // 동일한 지급 내역이 커밋된 경우에만 재처리를 성공으로 본다.
                if(receipt.stmt && mysql_stmt_errno(receipt.stmt)==1062 && paid.Owned(line)) continue;
                ok=false; break;
            }
            MYSQL_BIND wallet[]={line[1],line[3],line[3]};
            if(!credit.Execute(wallet)){ok=false;break;}
        }
    }
    const bool uncertain=ok && mysql_commit(conn)!=0;
    // 커밋 결과를 믿을 수 없는 연결은 폐기한다. 미커밋 상태가 다음 사용자에게 넘어가지 않는다.
    if(uncertain || (!ok && mysql_rollback(conn))){
        mysql_close(conn);
        conn=nullptr;
    }
    ReturnConnection(conn);
    if(!uncertain) return ok;
    // 기존 연결과 분리된 세션에서 마지막 타격 당시 전원의 지급 내역을 대조한다.
    MYSQL* verify=GetConnection();
    if(!verify) return false;
    bool confirmed=true;
    {
        DungeonStatement paid(verify,
            "SELECT 1 FROM dungeon_receipt WHERE run_id=UNHEX(?) AND character_id=? AND map_id=? AND tokens=?");
        for(auto [character,user]:party){
            MYSQL_BIND args[4]{};
            args[0].buffer_type=MYSQL_TYPE_STRING;
            args[0].buffer=const_cast<char*>(run.data());
            args[0].buffer_length=32;
            args[1]=DungeonParam(&character,MYSQL_TYPE_LONGLONG);
            args[2]=DungeonParam(&map,MYSQL_TYPE_LONG);
            args[3]=DungeonParam(&tokens,MYSQL_TYPE_LONG);
            if(!paid.Owned(args)){confirmed=false;break;}
        }
    }
    ReturnConnection(verify);
    return confirmed;
}
