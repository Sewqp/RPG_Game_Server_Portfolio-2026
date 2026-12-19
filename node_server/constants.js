// HTTP 프로필 JSON은 게임 서버의 이진 상태 키와 분리한다.
const CHARACTER_STAT_CACHE_KEY = 'character:profile:';
const SESSION_CACHE_KEY        = 'auth_session:';

module.exports = { CHARACTER_STAT_CACHE_KEY, SESSION_CACHE_KEY };
