#pragma once

#include "workspace.hpp"
#include <filesystem>
#include <memory>
#include <sqlite3.h>

namespace ur {

class SessionStore {
public:
    enum class Access { Write, Read, SaveFile };
    explicit SessionStore(const std::filesystem::path& file, Access access = Access::Write);
    ~SessionStore();
    SessionStore(const SessionStore&) = delete;
    SessionStore& operator=(const SessionStore&) = delete;

    int64_t saveSession(const Session& session, bool (*cancel)() = nullptr, const ScanJob* job = nullptr);
    std::vector<Session> listSessions() const;
    Session loadSession(int64_t id) const;
    void saveJob(const ScanJob& job, bool replace = true);
    void saveNewJob(const ScanJob& job, bool (*cancel)());
    std::vector<std::string> listJobs() const;
    std::optional<ScanJob> loadJob(const std::string& name) const;
    void setFavorite(const std::string& kind, const std::string& target, bool favorite);
    std::vector<std::string> favorites(const std::string& kind) const;
    std::vector<std::string> ignoreRules() const;
    void setIgnoreRules(const std::vector<std::string>& rules);

private:
    sqlite3* db_ = nullptr;
    void exec(const char* sql) const;
};

} // namespace ur
