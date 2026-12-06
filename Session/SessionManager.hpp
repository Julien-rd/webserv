#pragma once

#include <ctime>
#include <map>
#include <string>

#define SESSION_COOKIE "webserv_session"
#define SESSION_TTL 1800    // s of inactivity before a session is forgotten
#define SESSION_MAX 10000   // sessions kept at most; the least recently used one goes first

// Server-side sessions for locations with "session on;". The browser only holds a random id
// in the webserv_session cookie; everything else lives here, in the server's memory.
struct Session {
    std::string                        id;
    time_t                             created;
    time_t                             lastSeen;
    unsigned long                      requests;  // requests made with this session
    std::map<std::string, std::string> data;      // set by CGIs with "X-Session-Set: key=value"
};

class SessionManager {
  public:
    static SessionManager &instance();

    Session    *find(const std::string &id);  // NULL if unknown or expired
    Session    &create(time_t now);
    void        destroy(const std::string &id);
    void        expire(time_t now);           // drops idle sessions, at most once a minute
    size_t      count(void) const;

    static std::string cookieHeader(const std::string &id);  // Set-Cookie line, no CRLF
    static std::string expiredCookieHeader(void);
    static std::string idFromCookies(const std::string &cookieHeader);

  private:
    SessionManager();
    SessionManager(const SessionManager &);
    SessionManager &operator=(const SessionManager &);

    std::string newId(void);

    std::map<std::string, Session> _sessions;
    unsigned long             _seed;
    time_t                         _lastExpire;
};
