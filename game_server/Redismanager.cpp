#include "RedisManager.h"
#include <charconv>
#include "AsyncLogger.h"

RedisManager& RedisManager::GetInstance() {
    static RedisManager instance;
    return instance;
}

RedisManager::RedisManager() : m_context(nullptr) {}

RedisManager::~RedisManager() {
    if (m_context != nullptr) {
        redisFree(m_context);
    }
}

void RedisManager::Init(const std::string& host, int port) {
    m_context = redisConnect(host.c_str(), port);
    if (m_context == nullptr || m_context->err) {
        AsyncLogger::GetInstance().LogError("Redis 연결 실패");
        return;
    }
    AsyncLogger::GetInstance().Log("Redis 연결 완료");
}

std::string RedisManager::MakeCharacterStatKey(uint64_t characterId) const {
    return "character:stat:" + std::to_string(characterId);
}

std::string RedisManager::MakeSessionKey(uint64_t sessionId) const {
    return "game_session:" + std::to_string(sessionId);
}

bool RedisManager::SetCharacterStat(uint64_t characterId, const PKT_CharacterStat& stat) {
    std::lock_guard<std::mutex> lock(m_lock);
    if (!m_context || !ValidCharacterStat(characterId, stat)) return false;
    auto key = MakeCharacterStatKey(characterId);
    // 저장 대기 중인 값은 만료시키지 않는다. 등록 실패 시 기존 값은 유지한다.
    static const char script[] =
        "redis.call('SADD',KEYS[2],ARGV[1]); "
        "redis.call('SET',KEYS[1],ARGV[2]); return 1";
    auto* reply = static_cast<redisReply*>(redisCommand(m_context,
        "EVAL %s 2 %s %s %s %b", script, key.c_str(), DIRTY_SET_KEY,
        std::to_string(characterId).c_str(), &stat, sizeof(stat)));
    bool ok = reply && reply->type == REDIS_REPLY_INTEGER && reply->integer == 1;
    if (reply) freeReplyObject(reply);
    return ok;
}

// 단일 저장 워커가 기록한 스냅샷과 다르면 다음 주기에 최신 값을 저장한다.
bool RedisManager::ConfirmSaved(uint64_t characterId, const PKT_CharacterStat& saved) {
    std::lock_guard<std::mutex> lock(m_lock);
    static const char script[] =
        "if redis.call('GET',KEYS[1]) ~= ARGV[2] then return 0 end; "
        "redis.call('EXPIRE',KEYS[1],ARGV[3]); "
        "return redis.call('SREM',KEYS[2],ARGV[1])";
    auto* reply = static_cast<redisReply*>(redisCommand(m_context,
        "EVAL %s 2 %s %s %s %b %d", script, MakeCharacterStatKey(characterId).c_str(),
        DIRTY_SET_KEY, std::to_string(characterId).c_str(), &saved, sizeof(saved), EXPIRE_SECONDS));
    bool ok = reply && reply->type == REDIS_REPLY_INTEGER && reply->integer == 1;
    if (reply) freeReplyObject(reply);
    return ok;
}

bool RedisManager::GetCharacterStat(uint64_t characterId, PKT_CharacterStat& outStat) {
    std::lock_guard<std::mutex> lock(m_lock);
    auto key = MakeCharacterStatKey(characterId);
    redisReply* reply = reinterpret_cast<redisReply*>(
        redisCommand(m_context, "GET %s", key.c_str()));
    if (!reply || reply->type != REDIS_REPLY_STRING || reply->len != sizeof(outStat)) {
        AsyncLogger::GetInstance().Log("캐릭터 스탯 캐시 없음");
        freeReplyObject(reply);
        return false;
    }
    memcpy(&outStat, reply->str, sizeof(PKT_CharacterStat));
    freeReplyObject(reply);
    return ValidCharacterStat(characterId, outStat);
}

bool RedisManager::DeleteCharacterStat(uint64_t characterId) {
    std::lock_guard<std::mutex> lock(m_lock);
    auto key = MakeCharacterStatKey(characterId);
    redisReply* reply = reinterpret_cast<redisReply*>(
        redisCommand(m_context, "DEL %s", key.c_str()));
    freeReplyObject(reply);
    return true;
}

bool RedisManager::SetSession(uint64_t sessionId, uint64_t characterId) {
    std::lock_guard<std::mutex> lock(m_lock);
    auto key   = MakeSessionKey(sessionId);
    auto value = std::to_string(characterId);
    redisReply* reply = reinterpret_cast<redisReply*>(
        redisCommand(m_context, "SET %s %s EX %d",
            key.c_str(), value.c_str(), EXPIRE_SECONDS));
    if (reply == nullptr || reply->type == REDIS_REPLY_ERROR) {
        AsyncLogger::GetInstance().LogError("세션 저장 실패");
        freeReplyObject(reply);
        return false;
    }
    freeReplyObject(reply);
    return true;
}

bool RedisManager::GetSession(uint64_t sessionId, uint64_t& outCharacterId) {
    std::lock_guard<std::mutex> lock(m_lock);
    auto key = MakeSessionKey(sessionId);
    redisReply* reply = reinterpret_cast<redisReply*>(
        redisCommand(m_context, "GET %s", key.c_str()));
    if (reply == nullptr || reply->type == REDIS_REPLY_NIL) {
        AsyncLogger::GetInstance().Log("세션 캐시 없음");
        freeReplyObject(reply);
        return false;
    }
    outCharacterId = std::stoull(reply->str);
    freeReplyObject(reply);
    return true;
}

bool RedisManager::DeleteSession(uint64_t sessionId) {
    std::lock_guard<std::mutex> lock(m_lock);
    auto key = MakeSessionKey(sessionId);
    redisReply* reply = reinterpret_cast<redisReply*>(
        redisCommand(m_context, "DEL %s", key.c_str()));
    freeReplyObject(reply);
    return true;
}

std::vector<uint64_t> RedisManager::GetDirtyIds() {
    std::lock_guard<std::mutex> lock(m_lock);
    std::vector<uint64_t> ids;

    redisReply* reply = reinterpret_cast<redisReply*>(
        redisCommand(m_context, "SMEMBERS %s", DIRTY_SET_KEY));
    if (!reply || reply->type != REDIS_REPLY_ARRAY) {
        if (reply) freeReplyObject(reply);
        return ids;
    }

    ids.reserve(reply->elements);
    for (size_t i = 0; i < reply->elements; ++i)
        ids.push_back(std::stoull(reply->element[i]->str));
    freeReplyObject(reply);

    return ids;
}

bool RedisManager::ConsumeStatTicket(const uint8_t* bytes, uint64_t character,
    uint64_t& user, std::string& fingerprint) {
    constexpr char hex[]="0123456789abcdef";
    std::string key="stat_ticket:";
    for (int i=0;i<32;++i) {
        key+=hex[bytes[i]>>4];
        key+=hex[bytes[i]&15];
    }
    // Redis 3에서도 두 연결이 같은 표를 소비하지 못하도록 읽기와 삭제를 묶는다.
    static const char script[] =
        "local v=redis.call('GET',KEYS[1]); if not v then return nil end; "
        "local u,c,h=string.match(v,'^(%d+):(%d+):(%x+)$'); "
        "if not u or c~=ARGV[1] then return nil end; "
        "redis.call('DEL',KEYS[1]); return u..':'..h";
    std::lock_guard<std::mutex> lock(m_lock);
    if (!m_context) return false;
    auto* r=static_cast<redisReply*>(redisCommand(m_context, "EVAL %s 1 %s %s",
        script,key.c_str(),std::to_string(character).c_str()));
    std::string grant;
    if (r && r->type==REDIS_REPLY_STRING) grant.assign(r->str,r->len);
    if (r) freeReplyObject(r);
    const auto pos=grant.find(':');
    if (pos==std::string::npos || pos+41!=grant.size()) return false;
    const auto n=std::from_chars(grant.data(),grant.data()+pos,user);
    if (n.ec!=std::errc{} || n.ptr!=grant.data()+pos || !user) return false;
    fingerprint=grant.substr(pos+1);
    return true;
}

bool RedisManager::ReadCurrentStat(uint64_t user, const std::string& fingerprint,
    uint64_t character, PKT_CharacterStat& dbValue) {
    // 로그인 교체/만료 검사와 캐시 읽기를 묶는다. 미저장 캐시 유실 시 옛 DB 값을 반환하지 않는다.
    static const char script[] =
        "local token=redis.call('GET',KEYS[1]); "
        "if not token or redis.sha1hex(token)~=ARGV[1] then return nil end; "
        "local v=redis.call('GET',KEYS[2]); if v then return v end; "
        "if redis.call('SISMEMBER',KEYS[3],ARGV[2])==1 then return nil end; return 1";
    std::lock_guard<std::mutex> lock(m_lock);
    if (!m_context) return false;
    auto* r=static_cast<redisReply*>(redisCommand(m_context,
        "EVAL %s 3 %s %s %s %s %s",script,("auth_session:"+std::to_string(user)).c_str(),
        MakeCharacterStatKey(character).c_str(),DIRTY_SET_KEY,fingerprint.c_str(),
        std::to_string(character).c_str()));
    if (!r) return false;
    bool ok=r->type==REDIS_REPLY_INTEGER && r->integer==1;
    if (r->type==REDIS_REPLY_STRING && r->len==sizeof(dbValue)) {
        memcpy(&dbValue,r->str,sizeof(dbValue));
        ok=ValidCharacterStat(character,dbValue);
    }
    freeReplyObject(r);
    return ok;
}
