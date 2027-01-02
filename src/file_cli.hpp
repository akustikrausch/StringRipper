#pragma once

#include "cli_args.hpp"
#include "petscii.hpp"
#include "result_tools.hpp"
#include "scan_service.hpp"
#include "session_store.hpp"
#include "version.h"
#include <csignal>
#include <cstdio>
#include <fstream>
#include <thread>
#include <tuple>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ur {

inline constexpr char fileHelp[] =
    "StringRipper " SR_VER_STR " - search local files\n"
    "Usage: stringripper [options] PATH ... | --file PATH | --folder DIR\n"
    "  -h --help   -V --version   -- end options    --cli force command mode\n"
    "  --include GLOBS --exclude GLOBS    recursive, comma-separated\n"
    "  --min-size N --max-size N          bytes, maximum must be positive\n"
    "  --modified-after UNIX --modified-before UNIX\n"
    "  --range-start N --range-end N      bytes, end exclusive, decimal or 0x\n"
    "  --threads N                        1..64 workers\n"
    "  --scheme LIST --no-crap            URLs (default), comma-separated schemes\n"
    "  --regex PAT [--whole-word] | --preset IDS | --user-preset NAME\n"
    "  --icase --list-presets --list-user-presets --presets-file PATH\n"
    "  --no-ascii --no-utf16 --no-base64 --no-hex --no-escaped --no-inflate\n"
    "  --filter TEXT --by-site --ignore RULE (repeatable) --ignore-file PATH --use-ignore\n"
    "  --live SECONDS [--passes N] [--new-only]   JSON lines, interval 1..3600\n"
    "  --inspect OFFSET [--length 1..65536] [--petscii upper|mixed] --file PATH\n"
    "  --format txt|csv|json|sqlite|list|values|stats  --out NEWFILE\n"
    "  --db FILE --save-session NAME --list-sessions --open-session ID\n"
    "  --compare-sessions ID ID [--format json] --new-since ID\n"
    "  --save-job NAME --run-job NAME --list-jobs   up to 1024 input paths per job\n"
    "  --favorite PATH --unfavorite PATH --favorites\n"
    "  --out creates a new file. Standalone sqlite --out excludes --db and --save-job.\n"
    "  ZIP/LhA and DMS depend on the build. ADF is built in.\n"
    "  Results on stdout. Errors on stderr. Scan exit 0 hits, 1 empty, 2 error, 130 interrupted.\n";

#ifdef _WIN32
inline std::atomic<bool> interrupted{false};
inline BOOL WINAPI interruptFileScan(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    interrupted = true;
    return TRUE;
}
#else
inline volatile std::sig_atomic_t interrupted = 0;
#endif

inline bool cliWrite(bool error, std::string_view text) {
#ifdef _WIN32
    HANDLE stream = GetStdHandle(error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    while (!text.empty()) {
        DWORD n = 0;
        if (!WriteFile(stream, text.data(), DWORD(std::min<size_t>(text.size(), 65536)), &n, nullptr) || !n)
            return false;
        text.remove_prefix(n);
    }
    return true;
#else
    auto* stream = error ? stderr : stdout;
    return std::fwrite(text.data(), 1, text.size(), stream) == text.size() && std::fflush(stream) == 0;
#endif
}

inline bool fileInterrupted() { return interrupted != 0; }

inline bool sameOutput(const std::filesystem::path& a, const std::filesystem::path& b) {
    auto x = std::filesystem::weakly_canonical(std::filesystem::absolute(a));
    auto y = std::filesystem::weakly_canonical(std::filesystem::absolute(b));
#ifdef _WIN32
    return CompareStringOrdinal(x.c_str(), -1, y.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
    return x == y;
#endif
}

class FileOutput {
    std::filesystem::path path_, temp_;
public:
    explicit FileOutput(const std::filesystem::path& path) : path_(path) {
        if (path_.empty()) return;
        if (std::filesystem::exists(std::filesystem::symlink_status(path_)))
            throw std::runtime_error("output exists: " + pathUtf8(path_));
        temp_ = path_;
        temp_ += ".part-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    }
    FileOutput(const FileOutput&) = delete;
    ~FileOutput() {
        std::error_code ec;
        if (created_) std::filesystem::remove(temp_, ec);
    }
    void write(const std::string& data) {
        stage(data);
        finish(data);
    }
    void stage(const std::string& data) {
        if (path_.empty()) return;
        auto* fp = create();
        auto n = std::fwrite(data.data(), 1, data.size(), fp);
        if (std::fclose(fp) || n != data.size()) throw std::runtime_error("output write failed");
    }
    void finish(const std::string& data) {
        if (interrupted) throw std::runtime_error("interrupted");
        if (!path_.empty()) publish();
        else if (!cliWrite(false, data)) throw std::runtime_error("stdout write failed");
    }
    int64_t database(const Session& session) {
        if (std::fclose(create())) throw std::runtime_error("output close failed");
        auto id = SessionStore(temp_).saveSession(session, fileInterrupted);
        publish();
        return id;
    }
private:
    bool created_ = false;
    std::FILE* create() {
#ifdef _WIN32
        auto* fp = _wfopen(temp_.c_str(), L"wbx");
#else
        auto* fp = std::fopen(temp_.c_str(), "wbx");
#endif
        if (!fp) throw std::runtime_error("cannot write output: " + pathUtf8(path_));
        created_ = true;
        return fp;
    }
    void publish() {
        if (interrupted) throw std::runtime_error("interrupted");
#ifdef _WIN32
        if (!MoveFileW(temp_.c_str(), path_.c_str()))
            throw std::runtime_error("cannot publish: " + pathUtf8(path_));
        created_ = false;
#else
        std::filesystem::create_hard_link(temp_, path_);
#endif
    }
};

inline std::string inspectFile(const CliArgs& c) {
    const auto& file = c.inputs.front();
    if (!std::filesystem::is_regular_file(file) || c.offset > std::filesystem::file_size(file))
        throw std::runtime_error("expected a file and an offset within it");
    std::ifstream in(file, std::ios::binary);
    if (!in.seekg(static_cast<std::streamoff>(c.offset))) throw std::runtime_error("cannot seek input");
    std::string out;
    for (uint64_t pos = 0; pos < c.length; pos += 16) {
        char bytes[16], address[24];
        in.read(bytes, std::min<uint64_t>(16, c.length - pos));
        if (in.bad()) throw std::runtime_error("inspection read failed");
        if (!in.gcount()) break;
        std::snprintf(address, sizeof address, "%012llX  ", static_cast<unsigned long long>(pos + c.offset));
        out += address;
        std::string ascii, pet;
        for (int i = 0; i < 16; ++i) {
            if (i >= in.gcount()) { out += "   "; continue; }
            const auto b = uint8_t(bytes[i]);
            constexpr char hex[] = "0123456789ABCDEF";
            out += hex[b >> 4]; out += hex[b & 15]; out += ' ';
            ascii += b >= 32 && b <= 126 ? char(b) : '.';
            if (!c.petscii.empty()) detail::putUtf8(pet, petscii(b, c.petscii == "mixed"));
        }
        out += " " + ascii;
        if (!pet.empty()) out += "  " + pet;
        out += "\n";
    }
    return out;
}

inline void fileView(std::vector<Group>& groups, const CliArgs& cli) {
    if (!cli.ignore.empty())
        groups = filterIgnored(groups, IgnoreRules::parse(cli.ignore), nullptr, cli.options.mode == Mode::Urls);
    if (cli.bySite && cli.options.mode == Mode::Urls) groups = groupBySite(groups);
    if (!cli.filter.empty()) {
        const auto query = IgnoreRules::low(cli.filter);
        auto matches = [&](const std::string& s) { return IgnoreRules::low(s).find(query) != std::string::npos; };
        for (auto& g : groups) if (!matches(g.name))
            std::erase_if(g.items, [&](const Finding& f) {
                return !matches(f.value) && !matches(f.source) && !matches(encName(f.enc));
            });
        std::erase_if(groups, [](const Group& g) { return g.items.empty(); });
    }
}

inline std::string fileText(const std::vector<Group>& groups, const std::string& format) {
    if (format == "list") return plainList(foldDuplicates(groups));
    if (format == "stats") return dashboardText(summarizeResults(groups));
    if (format == "values") {
        std::string out;
        for (const auto& g : foldDuplicates(groups))
            for (const auto& f : g.items) out += f.value + "\n";
        return out;
    }
    return exportResults(groups, format);
}

inline int fileCommand(CliArgs& c) {
    if (c.help || c.version) return cliWrite(false, c.help ? fileHelp : "StringRipper " SR_VER_STR "\n") ? 0 : 2;
    using Access = SessionStore::Access;
    if (!c.outFile.empty() && (!c.jobName.empty() || !c.sessionName.empty()) &&
        c.format != "sqlite" && sameOutput(c.outFile, c.dbFile))
        throw std::runtime_error("database and output must be separate");
    FileOutput out(c.outFile);
    if (c.inspect) { out.write(inspectFile(c)); return 0; }
    if (c.listPresets || c.preset.list || c.listSessions || c.listJobs || c.listFavorites || !c.favorite.empty()) {
        std::string text;
        if (c.listPresets) {
            for (const auto& p : builtinPresets()) text += p.id + "\t" + p.label + "\n";
        } else if (c.preset.list) {
            for (const auto& p : c.preset.presets) text += p.name + "\n";
        } else {
            SessionStore db(c.dbFile, c.favorite.empty() ? Access::Read : Access::SaveFile);
            if (!c.favorite.empty()) { db.setFavorite("source", c.favorite, !c.removeFavorite); return 0; }
            if (c.listSessions) {
                for (const auto& s : db.listSessions())
                    text += std::to_string(s.id) + "\t" + s.name + "\t" + s.created + "\n";
            } else {
                for (const auto& name : c.listJobs ? db.listJobs() : db.favorites("source")) text += name + "\n";
            }
        }
        out.write(text);
        return 0;
    }
    if (!c.runJob.empty()) {
        auto job = SessionStore(c.dbFile, Access::Read).loadJob(c.runJob);
        if (!job) throw std::runtime_error("unknown job: " + c.runJob);
        if (job->sources.empty()) throw std::runtime_error("expected a file job");
        c.options = job->options; c.selection = job->files; c.inputs = job->sources;
    }
    for (const auto& p : c.inputs) {
        if (!std::filesystem::is_regular_file(p) && !std::filesystem::is_directory(p))
            throw std::runtime_error("invalid input: " + pathUtf8(p));
        std::error_code ec;
        if (std::filesystem::equivalent(p, c.dbFile, ec) &&
            (c.useIgnore || c.newSince || !c.jobName.empty() || !c.sessionName.empty() || c.format == "sqlite"))
            throw std::runtime_error("database is an input");
    }
    if (c.useIgnore) {
        auto rules = SessionStore(c.dbFile, Access::Read).ignoreRules();
        c.ignore.insert(c.ignore.end(), rules.begin(), rules.end());
    }
    if (!c.ignoreFile.empty()) {
        std::ifstream in(c.ignoreFile);
        bool first = true;
        for (std::string line; std::getline(in, line);) {
            if (first && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
            first = false;
            c.ignore.push_back(std::move(line));
        }
        if (!in.eof() || in.bad()) throw std::runtime_error("cannot read ignore file: " + pathUtf8(c.ignoreFile));
    }
    if (c.compareA) {
        SessionStore db(c.dbFile, Access::Read);
        auto left = db.loadSession(c.compareA), right = db.loadSession(c.compareB);
        fileView(left.groups, c); fileView(right.groups, c);
        auto delta = compareSessions(left.groups, right.groups);
        auto a = exportResults(delta.added, c.format), b = exportResults(delta.removed, c.format);
        out.write(c.format == "json" ? "{\"added\":" + a + ",\"removed\":" + b + "}\n" :
                                      "Added:\n" + a + "\nRemoved:\n" + b);
        return 0;
    }
    std::vector<Group> groups;
    if (c.openSession) {
        groups = SessionStore(c.dbFile, Access::Read).loadSession(c.openSession).groups;
    } else {
        Detector detector(c.options);
        poolSetup().threads = c.threads;
        std::vector<Group> previous;
        bool found = false;
        for (uint64_t pass = 1; ; ++pass) {
            bool denied = false;
            std::string notices;
            groups = scanPaths(detector, c.inputs, &denied, nullptr, [] { return interrupted != 0; },
                               c.selection, {}, &notices);
            if (interrupted) return 130;
            if (!notices.empty()) cliWrite(true, notices);
            if (denied) throw std::runtime_error("some sources could not be read");
            resolveDownloadHosts(groups);
            if (!c.live) break;
            fileView(groups, c);
            found |= countFindings(groups) != 0;
            auto delta = compareSessions(previous, groups);
            auto rows = fileText(c.newOnly ? delta.added : groups, "json");
            std::erase(rows, '\n');
            auto line = "{\"pass\":" + std::to_string(pass) +
                        ",\"added\":" + std::to_string(countFindings(delta.added)) +
                        ",\"removed\":" + std::to_string(countFindings(delta.removed)) +
                        ",\"unchanged\":" + std::to_string(countFindings(delta.unchanged)) +
                        ",\"rows\":" + rows + "}\n";
            if (interrupted) return 130;
            out.write(line);
            if (pass == c.passes) return found ? 0 : 1;
            previous = std::move(groups);
            for (uint32_t t = 0; t < c.live * 20; ++t) {
                if (interrupted) return 130;
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            if (interrupted) return 130;
        }
    }
    fileView(groups, c);
    if (c.newSince) {
        auto previous = SessionStore(c.dbFile, Access::Read).loadSession(c.newSince);
        fileView(previous.groups, c);
        groups = compareSessions(previous.groups, groups).added;
    }
    if (interrupted) return 130;
    const auto count = countFindings(groups);
    const auto text = c.format == "sqlite" ? std::string() : fileText(groups, c.format);
    if (interrupted) return 130;
    if (c.format != "sqlite") out.stage(text);
    if (interrupted) return 130;
    std::optional<ScanJob> job;
    if (!c.jobName.empty()) job = ScanJob{c.jobName, c.inputs, 0, c.options, c.selection, 0};
    if (c.format == "sqlite" || !c.sessionName.empty()) {
        std::string source;
        for (const auto& p : c.inputs) {
            if (!source.empty()) source += "; ";
            source += pathUtf8(p);
        }
        Session session{0, c.sessionName.empty() ? "Scan" : c.sessionName, source, "", std::move(groups)};
        auto id = c.format == "sqlite" && !c.outFile.empty() ? out.database(session) :
                  SessionStore(c.dbFile, Access::SaveFile).saveSession(session, fileInterrupted, job ? &*job : nullptr);
        cliWrite(true, "saved " + std::to_string(count) + " findings as session " + std::to_string(id) + "\n");
        if (c.format == "sqlite") return count ? 0 : 1;
    } else if (job) {
        SessionStore(c.dbFile, Access::SaveFile).saveNewJob(*job, fileInterrupted);
    }
    out.finish(text);
    if (!c.outFile.empty()) cliWrite(false, "wrote " + std::to_string(count) + " results to " + pathUtf8(c.outFile) + "\n");
    return c.openSession || count ? 0 : 1;
}

inline int runFiles(CliArgs& c) {
#ifdef _WIN32
    SetConsoleCtrlHandler(interruptFileScan, TRUE);
#else
    std::signal(SIGINT, [](int) { interrupted = 1; });
    std::signal(SIGPIPE, SIG_IGN);
#endif
    try { return fileCommand(c); }
    catch (const std::exception& e) {
        cliWrite(true, std::string("error: ") + e.what() + "\n");
        return interrupted ? 130 : 2;
    }
}

} // namespace ur
