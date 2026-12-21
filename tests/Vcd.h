#pragma once

// Reading two VCD files (LRM 21.7) and comparing the waveforms they record, for the
// differential corpus (corpus_test.cpp), which holds Clotho's dump against Icarus
// Verilog's.
//
// What is compared is the value of each signal at the end of each time step. Changes
// within a time step are an ordering detail of the simulator that wrote the file, not
// part of the waveform, and two simulators that agree on every settled value agree on
// the design. Times compare in femtoseconds, so files with different $timescale
// compare. A shortened vector value is widened to the declared size by the rules of
// 21.7.2.2, Table 21-8 (a leading x extends with x, z with z, 0 and 1 with 0), and a
// real compares as a number. Parameters are left out: they are constants, and
// simulators differ on whether $dumpvars lists them.

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace clotho::test::vcd {

// A time in femtoseconds. 64 bits hold about five hours of them, and a design with no
// time unit may count in seconds (Icarus's default, and Clotho's; 3.14.2.3 leaves it to
// the tool), so a few thousand clock periods would overflow.
using Time = unsigned __int128;

inline std::string time_text(Time t) {
    std::string digits;
    do {
        digits.insert(digits.begin(), static_cast<char>('0' + static_cast<int>(t % 10)));
        t /= 10;
    } while (t != 0);
    return digits;
}

struct Signal {
    uint32_t width = 0;
    bool     real  = false;
    // (time in fs, value at the end of that time step), in time order.
    std::vector<std::pair<Time, std::string>> changes;
};

struct Waveform {
    // By hierarchical name: scopes and the variable's reference, joined with '.',
    // without the bit range some writers append.
    std::map<std::string, Signal> signals;
};

namespace detail {

// The next whitespace-separated word of `text` from `at`, or empty at the end.
inline std::string_view word(std::string_view text, size_t& at) {
    while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at]))) {
        ++at;
    }
    const size_t start = at;
    while (at < text.size() && !std::isspace(static_cast<unsigned char>(text[at]))) {
        ++at;
    }
    return text.substr(start, at - start);
}

// Femtoseconds per unit of a $timescale's body ("1ps", "10 ns", "100fs").
inline uint64_t timescale_fs(std::string_view body) {
    std::string compact;
    for (const char c : body) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            compact += c;
        }
    }
    size_t digits = 0;
    while (digits < compact.size() && std::isdigit(static_cast<unsigned char>(compact[digits]))) {
        ++digits;
    }
    uint64_t magnitude = 0;
    std::from_chars(compact.data(), compact.data() + digits, magnitude);
    const std::string_view                          unit    = std::string_view(compact).substr(digits);
    constexpr std::pair<std::string_view, uint64_t> units[] = {
        { "fs", 1 },          { "ps", 1000 },          { "ns", 1000000 },
        { "us", 1000000000 }, { "ms", 1000000000000 }, { "s", 1000000000000000 }
    };
    for (const auto& [name, fs] : units) {
        if (unit == name && (magnitude == 1 || magnitude == 10 || magnitude == 100)) {
            return magnitude * fs;
        }
    }
    throw std::runtime_error(std::format("cannot read $timescale `{}`", body));
}

// A shortened vector value widened to `width` bits (21.7.2.2, Table 21-8).
inline std::string widen(std::string_view bits, uint32_t width) {
    std::string out;
    for (const char c : bits) {
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (out.size() >= width) {
        return out.substr(out.size() - width);
    }
    const char fill = out.empty() || out.front() == '1' || out.front() == '0' ? '0' : out.front();
    return std::string(width - out.size(), fill) + out;
}

} // namespace detail

// Reads a VCD file's text. Throws on what it cannot read, naming it.
inline Waveform parse(std::string_view text) {
    Waveform                                              wave;
    std::unordered_map<std::string, std::vector<Signal*>> by_code;
    std::vector<std::string>                              scopes;
    uint64_t                                              unit = 0;
    Time                                                  now  = 0;
    bool                                                  body = false;

    const auto set = [&](std::string_view code, std::string value) {
        const auto it = by_code.find(std::string(code));
        if (it == by_code.end()) {
            throw std::runtime_error(std::format("value change for undeclared identifier `{}`", code));
        }
        for (Signal* s : it->second) {
            if (!s->real) {
                value = detail::widen(value, s->width);
            }
            if (!s->changes.empty() && s->changes.back().first == now) {
                s->changes.back().second = value;
            } else {
                s->changes.emplace_back(now, value);
            }
        }
    };

    size_t at = 0;
    for (;;) {
        const std::string_view w = detail::word(text, at);
        if (w.empty()) {
            break;
        }
        if (w.front() == '$') {
            if (w == "$end" || w == "$dumpvars" || w == "$dumpall" || w == "$dumpon" || w == "$dumpoff") {
                // $dumpoff's x values are value changes like any other.
                continue;
            }
            // A declaration or comment section, to its $end.
            std::vector<std::string_view> args;
            for (std::string_view a = detail::word(text, at); a != "$end"; a = detail::word(text, at)) {
                if (a.empty()) {
                    throw std::runtime_error(std::format("{} has no $end", w));
                }
                args.push_back(a);
            }
            if (w == "$timescale") {
                std::string bodytext;
                for (const std::string_view a : args) {
                    bodytext += a;
                }
                unit = detail::timescale_fs(bodytext);
            } else if (w == "$scope") {
                if (args.size() < 2) {
                    throw std::runtime_error("$scope without a name");
                }
                scopes.emplace_back(args[1]);
            } else if (w == "$upscope") {
                if (scopes.empty()) {
                    throw std::runtime_error("$upscope outside any scope");
                }
                scopes.pop_back();
            } else if (w == "$var") {
                // $var type size code reference [range] $end
                if (args.size() < 4) {
                    throw std::runtime_error("$var with fewer than four fields");
                }
                if (args[0] == "parameter") {
                    // Declared, so its value changes are read, but recorded nowhere.
                    by_code.try_emplace(std::string(args[2]));
                    continue;
                }
                std::string name;
                for (const std::string& s : scopes) {
                    name += s + ".";
                }
                name += args[3];
                Signal& s = wave.signals[name];
                s.width   = static_cast<uint32_t>(std::stoul(std::string(args[1])));
                s.real    = args[0] == "real" || args[0] == "realtime";
                by_code[std::string(args[2])].push_back(&s);
            } else if (w == "$enddefinitions") {
                body = true;
            }
            continue;
        }
        if (!body) {
            throw std::runtime_error(std::format("`{}` before $enddefinitions", w));
        }
        if (unit == 0) {
            throw std::runtime_error("no $timescale");
        }
        switch (w.front()) {
            case '#': {
                uint64_t t = 0;
                std::from_chars(w.data() + 1, w.data() + w.size(), t);
                now = static_cast<Time>(t) * unit;
                break;
            }
            case 'b':
            case 'B':
                set(detail::word(text, at), std::string(w.substr(1)));
                break;
            case 'r':
            case 'R': {
                const std::string_view code = detail::word(text, at);
                set(code, std::format("{}", std::strtod(std::string(w.substr(1)).c_str(), nullptr)));
                break;
            }
            case '0':
            case '1':
            case 'x':
            case 'X':
            case 'z':
            case 'Z':
                set(w.substr(1), std::string(1, w.front()));
                break;
            default:
                throw std::runtime_error(std::format("cannot read `{}`", w));
        }
    }
    return wave;
}

// Whether `name` matches `pattern`, where `*` stands for any run of characters.
inline bool matches(std::string_view pattern, std::string_view name) {
    const size_t star = pattern.find('*');
    if (star == std::string_view::npos) {
        return pattern == name;
    }
    if (!name.starts_with(pattern.substr(0, star))) {
        return false;
    }
    const std::string_view rest = pattern.substr(star + 1);
    for (size_t at = star; at <= name.size(); ++at) {
        if (matches(rest, name.substr(at))) {
            return true;
        }
    }
    return false;
}

// The first way `got` differs from `want`, or empty when they record the same
// waveform. A signal in only one of them is a difference unless an `unmatched`
// pattern (`*` for any run of characters) names it. The values of a signal a
// `scheduling_dependent` pattern names are not compared: an order the LRM leaves
// open (4.7) decides them.
inline std::string compare(const Waveform&              got,
                           const Waveform&              want,
                           const std::set<std::string>& unmatched,
                           const std::set<std::string>& scheduling_dependent = {}) {
    const auto any = [](const std::set<std::string>& patterns, const std::string& name) {
        return std::any_of(patterns.begin(), patterns.end(), [&](const std::string& p) { return matches(p, name); });
    };
    const auto listed = [&](const std::string& name) { return any(unmatched, name); };
    for (const auto& [name, s] : got.signals) {
        if (!want.signals.contains(name) && !listed(name)) {
            return std::format("{} is dumped by clotho but not by icarus", name);
        }
    }
    for (const auto& [name, s] : want.signals) {
        if (!got.signals.contains(name) && !listed(name)) {
            return std::format("{} is dumped by icarus but not by clotho", name);
        }
    }
    struct First {
        Time        time = ~Time{ 0 };
        std::string what;
    } first;
    for (const auto& [name, w] : want.signals) {
        const auto it = got.signals.find(name);
        if (it == got.signals.end() || any(scheduling_dependent, name)) {
            continue;
        }
        const Signal& g = it->second;
        if (g.width != w.width) {
            return std::format("{} is {} bits wide in clotho's dump, {} in icarus's", name, g.width, w.width);
        }
        size_t                     gi = 0;
        size_t                     wi = 0;
        std::optional<std::string> gv;
        std::optional<std::string> wv;
        while (gi < g.changes.size() || wi < w.changes.size()) {
            const Time t = std::min(gi < g.changes.size() ? g.changes[gi].first : ~Time{ 0 },
                                    wi < w.changes.size() ? w.changes[wi].first : ~Time{ 0 });
            if (t >= first.time) {
                break;
            }
            if (gi < g.changes.size() && g.changes[gi].first == t) {
                gv = g.changes[gi++].second;
            }
            if (wi < w.changes.size() && w.changes[wi].first == t) {
                wv = w.changes[wi++].second;
            }
            if (gv != wv) {
                first = { t,
                          std::format("{} at {} fs: clotho {}, icarus {}",
                                      name,
                                      time_text(t),
                                      gv.value_or("(no value)"),
                                      wv.value_or("(no value)")) };
                break;
            }
        }
    }
    return first.what;
}

} // namespace clotho::test::vcd
