#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct Config {
    double delay_seconds = 2.0;
    std::vector<unsigned> exclude{0};
};

std::filesystem::path module_directory(HINSTANCE instance)
{
    std::wstring buffer(32768, L'\0');
    const DWORD len = GetModuleFileNameW(
        instance,
        buffer.data(),
        static_cast<DWORD>(buffer.size()));

    if (len == 0 || len >= buffer.size()) {
        throw std::runtime_error("GetModuleFileNameW failed");
    }

    buffer.resize(len);
    return std::filesystem::path(buffer).parent_path();
}

std::string trim(std::string value)
{
    const auto not_space = [](unsigned char c) {
        return !std::isspace(c);
    };

    value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
    return value;
}

unsigned parse_unsigned(std::string_view text)
{
    if (text.empty()) {
        throw std::runtime_error("Expected an unsigned integer");
    }

    std::string value(text);
    char* end = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(value.c_str(), &end, 10);

    if (errno == ERANGE || parsed > std::numeric_limits<unsigned>::max() ||
        end == value.c_str() || *end != '\0') {
        throw std::runtime_error("Invalid unsigned integer: " + value);
    }

    return static_cast<unsigned>(parsed);
}

double parse_delay(std::string_view text)
{
    if (text.empty()) {
        throw std::runtime_error("delay cannot be empty");
    }

    std::string value(text);
    char* end = nullptr;
    errno = 0;
    const double parsed = std::strtod(value.c_str(), &end);

    if (errno == ERANGE || end == value.c_str() || *end != '\0' ||
        !std::isfinite(parsed) || parsed < 0.0) {
        throw std::runtime_error("Invalid delay value: " + value);
    }

    constexpr double max_delay_seconds =
        static_cast<double>(std::numeric_limits<DWORD>::max()) / 1000.0;

    if (parsed > max_delay_seconds) {
        throw std::runtime_error("delay is too large for Sleep()");
    }

    return parsed;
}

std::vector<unsigned> parse_exclude(std::string_view text)
{
    std::vector<unsigned> result;
    std::string remaining(text);
    size_t offset = 0;

    while (offset <= remaining.size()) {
        const size_t comma = remaining.find(',', offset);
        const size_t end = comma == std::string::npos ? remaining.size() : comma;
        const std::string item = trim(remaining.substr(offset, end - offset));

        if (!item.empty()) {
            result.push_back(parse_unsigned(item));
        }

        if (comma == std::string::npos) {
            break;
        }
        offset = comma + 1;
    }

    return result;
}

Config read_config(const std::filesystem::path& directory)
{
    Config cfg;
    const auto path = directory / L"affinity.cfg";

    std::ifstream file(path);
    if (!file) {
        return cfg;
    }

    std::string line;
    unsigned line_number = 0;

    while (std::getline(file, line)) {
        ++line_number;
        line = trim(line);

        if (line.empty() || line.front() == '#' || line.front() == ';') {
            continue;
        }

        const size_t equals = line.find('=');
        if (equals == std::string::npos) {
            throw std::runtime_error(
                "Invalid affinity.cfg line " + std::to_string(line_number));
        }

        const std::string key = trim(line.substr(0, equals));
        const std::string value = trim(line.substr(equals + 1));

        if (key == "delay") {
            cfg.delay_seconds = parse_delay(value);
        } else if (key == "exclude") {
            cfg.exclude = parse_exclude(value);
        } else {
            throw std::runtime_error(
                "Unknown affinity.cfg key on line " + std::to_string(line_number) +
                ": " + key);
        }
    }

    return cfg;
}

DWORD_PTR make_exclude_mask(const std::vector<unsigned>& exclude)
{
    DWORD_PTR mask = 0;
    constexpr unsigned bit_count = sizeof(DWORD_PTR) * 8;

    for (const unsigned cpu : exclude) {
        if (cpu >= bit_count) {
            throw std::runtime_error(
                "CPU index " + std::to_string(cpu) +
                " exceeds affinity mask width");
        }

        mask |= (DWORD_PTR{1} << cpu);
    }

    return mask;
}

void set_processor_affinity(DWORD_PTR exclude_mask)
{
    HANDLE process = GetCurrentProcess();

    DWORD_PTR process_mask = 0;
    DWORD_PTR system_mask = 0;

    if (!GetProcessAffinityMask(process, &process_mask, &system_mask)) {
        throw std::runtime_error(
            "GetProcessAffinityMask failed: " + std::to_string(GetLastError()));
    }

    const DWORD_PTR new_mask = process_mask & ~exclude_mask;

    if (new_mask == 0) {
        throw std::runtime_error("CPU exclusion mask would disable all processors");
    }

    if (new_mask == process_mask) {
        return;
    }

    if (!SetProcessAffinityMask(process, new_mask)) {
        throw std::runtime_error(
            "SetProcessAffinityMask failed: " + std::to_string(GetLastError()));
    }
}

struct WorkerContext {
    HINSTANCE instance;
};

DWORD WINAPI worker_thread(LPVOID parameter)
{
    const auto* context = static_cast<WorkerContext*>(parameter);
    const HINSTANCE instance = context->instance;
    delete context;

    try {
        const auto directory = module_directory(instance);
        const Config config = read_config(directory);

        const auto delay_ms = static_cast<DWORD>(config.delay_seconds * 1000.0);
        Sleep(delay_ms);

        set_processor_affinity(make_exclude_mask(config.exclude));
    } catch (...) {
    }

    return 0;
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);

        auto* context = new WorkerContext{instance};
        HANDLE thread = CreateThread(nullptr, 0, worker_thread, context, 0, nullptr);

        if (thread != nullptr) {
            CloseHandle(thread);
        } else {
            delete context;
        }
    }

    return TRUE;
}
