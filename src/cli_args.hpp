#pragma once

#include "path_encoding.hpp"
#include "regex_presets.hpp"
#include "workspace.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace ur {

struct CliArgs {
    Options options;
    PresetCli preset;
    std::vector<std::filesystem::path> inputs;
    std::filesystem::path outFile, dbFile = "stringripper-sessions.sqlite";
    FileSelection selection;
    std::string format = "txt", name, sessionName, jobName, runJob, favorite, wait;
    std::vector<std::string> ignore;
    uint32_t pid = 0, every = 2, threads = 0;
    bool tree = false, version = false, bySite = false, listSessions = false;
    bool listPresets = false, useIgnore = false, removeFavorite = false;
    bool inspect = false, newOnly = false;
    uint32_t live = 0, passes = 0;
    int64_t newSince = 0;
    uint64_t offset = 0, length = 4096;
    std::string filter, petscii;
    std::filesystem::path ignoreFile;
    int64_t openSession = 0, compareA = 0, compareB = 0;
    bool help = false, listJobs = false, listFavorites = false;
};

inline uint64_t cliNumber(const std::string& value) {
    const bool hex = value.size() > 2 && value[0] == '0' && (value[1] == 'x' || value[1] == 'X');
    const std::size_t start = hex ? 2 : 0;
    if (value.empty() || start == value.size()) throw std::invalid_argument("invalid number: " + value);
    for (std::size_t i = start; i < value.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if (hex ? !std::isxdigit(c) : !std::isdigit(c)) throw std::invalid_argument("invalid number: " + value);
    }
    try { return std::stoull(value, nullptr, hex ? 16 : 10); }
    catch (...) { throw std::invalid_argument("invalid number: " + value); }
}

inline std::vector<std::string> cliCsv(const std::string& value) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= value.size()) {
        const auto end = value.find(',', start);
        const auto token = value.substr(start, end == std::string::npos ? end : end - start);
        if (token.empty()) throw std::invalid_argument("empty list item: " + value);
        out.push_back(token);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

inline CliArgs parseCliArgs(const std::vector<std::string>& args, PresetCli preset, bool windows) {
    CliArgs cli;
    cli.preset = std::move(preset);
    cli.options = cli.preset.options;
    cli.help = args.empty();
    bool custom = false, builtin = false;
    auto path = [](const std::string& text) {
        auto result = pathFromUtf8(text);
        if (!result) throw std::invalid_argument("invalid path: " + text);
        return *result;
    };
    auto signedNumber = [](const std::string& text) {
        const auto value = cliNumber(text);
        if (value > uint64_t(std::numeric_limits<int64_t>::max()))
            throw std::invalid_argument("invalid number: " + text);
        return static_cast<int64_t>(value);
    };
    auto sessionId = [&](const std::string& value) {
        auto id = signedNumber(value);
        if (!id) throw std::invalid_argument("session id must be positive");
        return id;
    };
    bool userPreset = false;
    std::unordered_set<std::string> seen;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto& a = args[i];
        if (a == "--") {
            while (++i < args.size()) cli.inputs.push_back(path(args[i]));
            break;
        }
        if (a.starts_with("--") && a != "--file" && a != "--folder" && a != "--ignore" &&
            a != "--user-preset" && !seen.insert(a).second)
            throw std::invalid_argument("duplicate option: " + a);
        auto next = [&]() -> std::string {
            if (++i >= args.size() || args[i].empty() || args[i].rfind("--", 0) == 0)
                throw std::invalid_argument("missing value for " + a);
            return args[i];
        };
        if (a == "--help" || a == "-h" || a == "/?") cli.help = true;
        else if (a == "--cli") {}
        else if (a == "--version" || a == "-V") cli.version = true;
        else if (a == "--filter") cli.filter = next();
        else if (a == "--by-site") cli.bySite = true;
        else if (a == "--whole-word") cli.options.customWholeWord = true;
        else if (a == "--live" || a == "--passes") {
            auto n = cliNumber(next());
            if (!n || n > (a == "--live" ? 3600u : UINT32_MAX))
                throw std::invalid_argument("invalid value for " + a);
            (a == "--live" ? cli.live : cli.passes) = uint32_t(n);
        }
        else if (a == "--new-only") cli.newOnly = true;
        else if (a == "--new-since") cli.newSince = sessionId(next());
        else if (a == "--list-sessions") cli.listSessions = true;
        else if (a == "--list-presets") cli.listPresets = true;
        else if (a == "--use-ignore") cli.useIgnore = true;
        else if (a == "--ignore-file") cli.ignoreFile = path(next());
        else if (a == "--inspect") { cli.inspect = true; cli.offset = signedNumber(next()); }
        else if (a == "--length") cli.length = cliNumber(next());
        else if (a == "--petscii") cli.petscii = next();
        else if (a == "--unfavorite") { cli.favorite = next(); cli.removeFavorite = true; }
        else if (a == "--file" || a == "--folder") {
            auto input = path(next());
            std::error_code ec;
            const auto type = std::filesystem::status(input, ec);
            if (ec || !(a == "--file" ? std::filesystem::is_regular_file(type) : std::filesystem::is_directory(type)))
                throw std::invalid_argument("invalid input for " + a + ": " + pathUtf8(input));
            cli.inputs.push_back(std::move(input));
        }
        else if (a == "--pid") {
            if (!windows) throw std::invalid_argument("--pid is Windows-only");
            const auto text = next();
            const auto value = cliNumber(text);
            if (!value || value > UINT32_MAX) throw std::invalid_argument("invalid pid: " + text);
            cli.pid = uint32_t(value);
        }
        else if (a == "--name") {
            if (!windows) throw std::invalid_argument("--name is Windows-only");
            cli.name = next();
        }
        else if (a == "--wait") {
            if (!windows) throw std::invalid_argument("--wait is Windows-only");
            cli.wait = next();
        }
        else if (a == "--every") {
            if (!windows) throw std::invalid_argument("--every is Windows-only");
            const auto text = next();
            const auto value = cliNumber(text);
            if (!value || value > 3600) throw std::invalid_argument("invalid interval: " + text);
            cli.every = uint32_t(value);
        }
        else if (a == "--threads") {
            const auto text = next();
            const auto value = cliNumber(text);
            if (!value || value > 64) throw std::invalid_argument("invalid thread count: " + text);
            cli.threads = uint32_t(value);
        }
        else if (a == "--tree") {
            if (!windows) throw std::invalid_argument("--tree is Windows-only");
            cli.tree = true;
        }
        else if (a == "--regex") {
            custom = true; cli.options.mode = Mode::Regex; cli.options.customRegex = next();
            cli.options.customLabel = "Custom"; cli.options.presets.clear(); cli.options.extraPatterns.clear();
        }
        else if (a == "--preset") {
            builtin = true; cli.options.mode = Mode::Regex; cli.options.presets = cliCsv(next());
            cli.options.customRegex.clear(); cli.options.extraPatterns.clear();
        }
        else if (a == "--scheme") {
            cli.options.schemes = cliCsv(next());
            for (auto& scheme : cli.options.schemes) {
                std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                               [](unsigned char c) { return char(std::tolower(c)); });
                if (!detail::schemeKnown(scheme)) throw std::invalid_argument("unknown scheme: " + scheme);
            }
        }
        else if (a == "--icase") cli.options.caseInsensitive = true;
        else if (a == "--no-crap") cli.options.dropCrap = false;
        else if (a == "--no-ascii") cli.options.ascii = false;
        else if (a == "--no-utf16") cli.options.utf16 = false;
        else if (a == "--no-base64") cli.options.base64 = false;
        else if (a == "--no-hex") cli.options.hex = false;
        else if (a == "--no-escaped") cli.options.escaped = false;
        else if (a == "--no-inflate") cli.options.inflate = false;
        else if (a == "--ignore") cli.ignore.push_back(next());
        else if (a == "--out") cli.outFile = path(next());
        else if (a == "--format") cli.format = next();
        else if (a == "--include") cli.selection.include = next();
        else if (a == "--exclude") cli.selection.exclude = next();
        else if (a == "--min-size") cli.selection.minSize = cliNumber(next());
        else if (a == "--max-size") cli.selection.maxSize = cliNumber(next());
        else if (a == "--modified-after") cli.selection.modifiedAfter = signedNumber(next());
        else if (a == "--modified-before") cli.selection.modifiedBefore = signedNumber(next());
        else if (a == "--range-start") cli.selection.rangeStart = cliNumber(next());
        else if (a == "--range-end") cli.selection.rangeEnd = cliNumber(next());
        else if (a == "--db") cli.dbFile = path(next());
        else if (a == "--save-session") cli.sessionName = next();
        else if (a == "--open-session") cli.openSession = sessionId(next());
        else if (a == "--compare-sessions") { cli.compareA = sessionId(next()); cli.compareB = sessionId(next()); }
        else if (a == "--save-job") cli.jobName = next();
        else if (a == "--run-job") cli.runJob = next();
        else if (a == "--list-jobs") cli.listJobs = true;
        else if (a == "--favorite") cli.favorite = next();
        else if (a == "--favorites") cli.listFavorites = true;
        else if (a == "--user-preset") { userPreset = true; next(); }
        else if (a == "--presets-file") next();
        else if (a == "--list-user-presets") {}
        else if (!a.empty() && a[0] == '-') throw std::invalid_argument("unknown option: " + a);
        else cli.inputs.push_back(path(a));
    }
    if (cli.help || cli.version) return cli;
    const auto& f = cli.selection;
    if ((f.rangeEnd && f.rangeEnd <= f.rangeStart) || (f.maxSize && f.maxSize < f.minSize) ||
        (f.modifiedBefore && f.modifiedBefore < f.modifiedAfter) || f.rangeStart > INT64_MAX ||
        f.rangeEnd > INT64_MAX || (seen.count("--range-end") && !f.rangeEnd))
        throw std::invalid_argument("invalid range or file selection");
    if ((seen.count("--max-size") && !f.maxSize) || (seen.count("--modified-before") && !f.modifiedBefore))
        throw std::invalid_argument("upper size and date limits must be positive");
    if (seen.count("--every") && cli.wait.empty()) throw std::invalid_argument("--every needs --wait");
    if (!cli.petscii.empty() && cli.petscii != "upper" && cli.petscii != "mixed")
        throw std::invalid_argument("--petscii expects upper or mixed");
    if ((seen.count("--length") || !cli.petscii.empty()) && !cli.inspect)
        throw std::invalid_argument("--length and --petscii need --inspect");
    if (cli.inspect && (cli.inputs.size() != 1 || !cli.length || cli.length > 65536))
        throw std::invalid_argument("--inspect needs one file and length 1..65536");
    const int processes = int(cli.pid != 0) + !cli.name.empty() + !cli.wait.empty();
    const int lists = cli.listJobs + cli.listFavorites + cli.listSessions + cli.preset.list + cli.listPresets;
    const int actions = lists + !cli.favorite.empty() + (cli.openSession != 0) +
                        (cli.compareA != 0) + !cli.runJob.empty() + processes + !cli.inputs.empty();
    if (processes && (cli.bySite || !cli.filter.empty() || cli.useIgnore || !cli.ignoreFile.empty() ||
                      cli.newSince || cli.format == "values" || cli.format == "list" || cli.format == "stats"))
        throw std::invalid_argument("file options require a file source");
    if (actions > 1 || (cli.removeFavorite && seen.count("--favorite")))
        throw std::invalid_argument("conflicting commands or input sources");
    if (!actions) throw std::invalid_argument("missing input or command, see --help");
    bool scanOption = userPreset;
    for (auto flag : {"--regex", "--preset", "--scheme", "--icase", "--whole-word", "--no-crap",
                      "--no-ascii", "--no-utf16", "--no-base64", "--no-hex", "--no-escaped",
                      "--no-inflate", "--include", "--exclude", "--min-size", "--max-size",
                      "--modified-after", "--modified-before", "--range-start", "--range-end"})
        scanOption |= seen.count(flag) != 0;
    bool view = cli.bySite || !cli.filter.empty() || !cli.ignore.empty() || !cli.ignoreFile.empty() || cli.useIgnore;
    bool save = !cli.jobName.empty() || !cli.sessionName.empty();
    if (!cli.live && (cli.passes || cli.newOnly))
        throw std::invalid_argument("--passes and --new-only need --live");
    if (cli.live && ((cli.inputs.empty() && cli.runJob.empty()) || cli.inspect || save || cli.newSince ||
        !cli.outFile.empty() || (seen.count("--format") && cli.format != "json")))
        throw std::invalid_argument("--live needs file input and JSON stdout without saves");
    if ((cli.inspect || lists || !cli.favorite.empty()) && (scanOption || save || view || cli.newSince ||
        cli.format != "txt" || cli.threads)) throw std::invalid_argument("incompatible command options");
    if (!cli.favorite.empty() && !cli.outFile.empty()) throw std::invalid_argument("favorite has no output");
    if ((cli.compareA || cli.openSession) && (scanOption || save || cli.threads || cli.format == "sqlite"))
        throw std::invalid_argument("incompatible session options");
    if (cli.compareA && (cli.newSince || (cli.format != "txt" && cli.format != "json")))
        throw std::invalid_argument("compare supports txt or json");
    if (!cli.runJob.empty() && (scanOption || !cli.jobName.empty()))
        throw std::invalid_argument("--run-job uses its saved scan options");
    if (!cli.jobName.empty() && (cli.inputs.size() > 1024 || cli.options.presets.size() > 1024 ||
        cli.options.schemes.size() > 1024 || cli.options.extraPatterns.size() > 1024))
        throw std::invalid_argument("saved jobs allow at most 1024 items per list");
    if (cli.format == "sqlite" && !cli.outFile.empty() && !cli.jobName.empty())
        throw std::invalid_argument("standalone sqlite output cannot save a job");
    if (cli.format == "sqlite" && !cli.outFile.empty() && seen.count("--db"))
        throw std::invalid_argument("choose --db or --out for sqlite");
    if (seen.count("--whole-word") && cli.options.customRegex.empty())
        throw std::invalid_argument("--whole-word needs --regex");
    if (custom && builtin) throw std::invalid_argument("--regex cannot be combined with --preset");
    if (!cli.wait.empty() && (cli.pid || !cli.name.empty() || !cli.inputs.empty()))
        throw std::invalid_argument("--wait cannot be combined with --pid, --name, --file or --folder");
    if (cli.tree && !cli.pid && cli.wait.empty()) throw std::invalid_argument("--tree needs --pid or --wait");
    for (const auto& id : cli.options.presets) {
        const auto& builtins = builtinPresets();
        if (std::none_of(builtins.begin(), builtins.end(), [&](const Preset& p) { return p.id == id; }))
            throw std::invalid_argument("unknown preset: " + id);
    }
    if (cli.format != "txt" && cli.format != "csv" && cli.format != "json" && cli.format != "sqlite" &&
        cli.format != "values" && cli.format != "list" && cli.format != "stats")
        throw std::invalid_argument("format must be txt, csv, json, sqlite, values, list or stats");
    for (const auto& input : cli.inputs) {
        std::error_code ec;
        if (!std::filesystem::exists(input, ec) || ec)
            throw std::invalid_argument("input does not exist: " + pathUtf8(input));
    }
    return cli;
}

} // namespace ur
