// SPDX-License-Identifier: MPL-2.0
// (this fork) The Python tools a mod's models and stages are made with. A PC runs them when the game starts; the Switch has
// no Python, so tools/switch/mod_prepare.py runs them while the game is built and keeps each one's answer beside what it
// made ("<out>.result.json", or "result.json" in a stage's folder). Here the answer is read instead of running the tool.
#pragma once
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../platform/process.h"

namespace prebuilt_tools {
inline bool enabled() {
#ifdef __SWITCH__
    return true;
#else
    static const bool on = [] { const char* e = std::getenv("WWHD_PREBUILT_TOOLS"); return e && *e == '1'; }();
    return on;  // (tests)
#endif
}
inline const std::string kPython = "prebuilt";  // stands for the Python command where the answers are read
inline std::filesystem::path answer(const std::filesystem::path& out) {
    if (std::filesystem::is_directory(out)) return out / "result.json";
    return out.string() + ".result.json";
}
// the tool's --out argument: what it makes, or the folder it makes it in
inline std::string out_of(const std::vector<std::string>& command) {
    for (size_t i = 0; i + 1 < command.size(); i++)
        if (command[i] == "--out") return command[i + 1];
    return {};
}
inline host::ProcessResult run(const std::vector<std::string>& command) {
    if (!enabled()) return host::run_process(command);
    host::ProcessResult r;
    const std::string out = out_of(command);
    std::ifstream f(answer(out), std::ios::binary);
    if (out.empty() || !f) {
        r.error = "it was not prepared on the PC (tools/switch/mod_prepare.py): " + std::filesystem::path(out).filename().string();
        return r;
    }
    r.output.assign(std::istreambuf_iterator<char>(f), {});
    r.code = 0;
    return r;
}
}  // namespace prebuilt_tools
