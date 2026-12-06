#include "SessionManager.hpp"

#include "../Logger/Logger.hpp"

#include <sstream>

SessionManager &SessionManager::instance() {
    static SessionManager manager;
    return manager;
}

SessionManager::SessionManager() : _lastExpire(0) {
    // xorshift64* seed: time + addresses of a static and a stack object (ASLR makes them vary).
    // Good enough for a demo; not a cryptographically secure session id.
    int local = 0;
    _seed = static_cast<unsigned long>(time(NULL)) * 0x9E3779B97F4A7C15UL;
    _seed ^= reinterpret_cast<unsigned long>(&local) << 7;
    _seed ^= reinterpret_cast<unsigned long>(this);
    if (_seed == 0)
        _seed = 0x2545F4914F6CDD1DUL;
}

SessionManager::SessionManager(const SessionManager &) {}

SessionManager &SessionManager::operator=(const SessionManager &) { return *this; }

std::string SessionManager::newId(void) {
    static const char  hex[] = "0123456789abcdef";
    std::string        id;
    unsigned long x;
    for (int block = 0; block < 2; ++block) {
        _seed ^= _seed >> 12;
        _seed ^= _seed << 25;
        _seed ^= _seed >> 27;
        x = _seed * 0x2545F4914F6CDD1DUL;
        for (int i = 0; i < 16; ++i, x >>= 4)
            id += hex[x & 0xF];
    }
    return id;
}

Session *SessionManager::find(const std::string &id) {
    if (id.empty())
        return NULL;
    std::map<std::string, Session>::iterator it = _sessions.find(id);
    if (it == _sessions.end())
        return NULL;
    if (time(NULL) - it->second.lastSeen > SESSION_TTL) {
        _sessions.erase(it);
        return NULL;
    }
    return &it->second;
}

Session &SessionManager::create(time_t now) {
    if (_sessions.size() >= SESSION_MAX) {  // evict the least recently used session
        std::map<std::string, Session>::iterator oldest = _sessions.begin();
        for (std::map<std::string, Session>::iterator it = _sessions.begin(); it != _sessions.end();
             ++it)
            if (it->second.lastSeen < oldest->second.lastSeen)
                oldest = it;
        _sessions.erase(oldest);
    }
    std::string id = newId();
    while (_sessions.count(id))
        id = newId();
    Session &session = _sessions[id];
    session.id = id;
    session.created = now;
    session.lastSeen = now;
    session.requests = 0;
    log(Level::INFO, "session " + id.substr(0, 8) + "... created");
    return session;
}

void SessionManager::destroy(const std::string &id) {
    if (_sessions.erase(id))
        log(Level::INFO, "session " + id.substr(0, 8) + "... destroyed");
}

void SessionManager::expire(time_t now) {
    if (now - _lastExpire < 60)
        return;
    _lastExpire = now;
    std::map<std::string, Session>::iterator it = _sessions.begin();
    while (it != _sessions.end()) {
        if (now - it->second.lastSeen > SESSION_TTL)
            _sessions.erase(it++);
        else
            ++it;
    }
}

size_t SessionManager::count(void) const { return _sessions.size(); }

std::string SessionManager::cookieHeader(const std::string &id) {
    std::ostringstream ss;
    ss << "Set-Cookie: " << SESSION_COOKIE << "=" << id << "; Path=/; Max-Age=" << SESSION_TTL
       << "; HttpOnly; SameSite=Lax";
    return ss.str();
}

std::string SessionManager::expiredCookieHeader(void) {
    return std::string("Set-Cookie: ") + SESSION_COOKIE + "=; Path=/; Max-Age=0; HttpOnly; SameSite=Lax";
}

// "a=1; webserv_session=abc; b=2" -> "abc"
std::string SessionManager::idFromCookies(const std::string &cookieHeader) {
    const std::string name = std::string(SESSION_COOKIE) + "=";
    size_t            pos = 0;
    while (pos < cookieHeader.size()) {
        while (pos < cookieHeader.size() && (cookieHeader[pos] == ' ' || cookieHeader[pos] == ';'))
            ++pos;
        size_t end = cookieHeader.find(';', pos);
        if (end == std::string::npos)
            end = cookieHeader.size();
        if (cookieHeader.compare(pos, name.size(), name) == 0)
            return cookieHeader.substr(pos + name.size(), end - pos - name.size());
        pos = end;
    }
    return "";
}
