#pragma once
// Companion Status Enhanced keeps one icon per companion at Interface/CompanionStatusEnhanced/<key>.swf, the key made
// from the follower's name (its widget drops spaces and turns ' and - into _), after its optional
// Interface/Config/CompanionStatusEnhanced/name_map.ini renames (`Name=Other`, one per line). Engine-free for the tests.
#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace b21teams::cseicons {
inline std::string Key(std::string_view name)
{
    std::string key;
    for (const char c : name)
        if (c != ' ') key.push_back(c == '\'' || c == '-' ? '_' : c);
    return key;
}

inline std::string_view Trim(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}

inline std::map<std::string, std::string, std::less<>> ParseNameMap(std::string_view text)
{
    std::map<std::string, std::string, std::less<>> names;
    while (!text.empty()) {
        const auto end = text.find('\n');
        const auto line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (const auto equals = line.find('='); equals != std::string_view::npos) {
            const auto from = Trim(line.substr(0, equals)), to = Trim(line.substr(equals + 1));
            if (!from.empty() && !to.empty()) names.insert_or_assign(std::string(from), std::string(to));
        }
    }
    return names;
}

inline bool StartsWithNoCase(std::string_view text, std::string_view prefix)
{
    return text.size() >= prefix.size() &&
           std::ranges::equal(text.substr(0, prefix.size()), prefix, [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
}

// The icon files to try for a follower, best first. Sim Settlements 2 registers its characters' icons with an SS2
// prefix, so a member from an SS2 plugin also tries that. CSE's own fallback and counter art never stand for anyone.
inline std::vector<std::string> Candidates(std::string_view name, std::string_view plugin, const std::map<std::string, std::string, std::less<>>& names)
{
    if (const auto renamed = names.find(Trim(name)); renamed != names.end()) name = renamed->second;
    const auto key = Key(Trim(name));
    std::vector<std::string> keys;
    if (key.empty()) return keys;
    keys.push_back(key);
    if (StartsWithNoCase(plugin, "SS2") && !StartsWithNoCase(key, "SS2")) keys.push_back("SS2" + key);
    std::erase_if(keys, [](const std::string& k) {
        std::string lower(k);
        std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return lower == "vaultboy" || lower == "stimpak" || lower == "grenade";
    });
    return keys;
}
}
