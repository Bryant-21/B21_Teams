#pragma once
// Companion icons in place of rendered portraits: the lists (curated, custom, the random ledger), each entry a base
// NPC by plugin + formId and an image path relative to the list's own folder. Engine-free, so the tests drive it.
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace b21teams::icons {
// rendered: the 3D portrait. curated / custom: that list, else a random icon from the pool folder. random: the pool.
// With no icon found the rendered portrait shows.
enum class Source : std::uint8_t { Rendered, Curated, Custom, Random };

inline Source ParseSource(std::string_view value)
{
    if (value == "curated") return Source::Curated;
    if (value == "custom") return Source::Custom;
    if (value == "random") return Source::Random;
    return Source::Rendered;
}

struct Entry {
    std::string plugin;
    std::uint32_t formId{};
    std::string icon;
    std::string name;  // "_name": for people reading the file
};

inline std::string Lower(std::string_view text)
{
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// {"icons": [{"plugin", "formId" ("0x002F1E" or a number), "icon", "_name"}]}; bad entries go to `errors`.
inline std::vector<Entry> ParseList(std::string_view text, std::vector<std::string>& errors)
{
    std::vector<Entry> entries;
    const auto json = nlohmann::json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object() || !json.contains("icons") || !json["icons"].is_array()) {
        errors.emplace_back("not a list: expected {\"icons\": [...]}");
        return entries;
    }
    for (const auto& item : json["icons"]) {
        const auto string = [&](const char* key) {
            const auto field = item.is_object() ? item.find(key) : item.end();
            return field != item.end() && field->is_string() ? field->get<std::string>() : std::string{};
        };
        Entry entry;
        entry.plugin = string("plugin");
        entry.icon = string("icon");
        entry.name = string("_name");
        bool id = false;
        if (const auto field = item.is_object() ? item.find("formId") : item.end(); field != item.end()) {
            if (field->is_number_unsigned()) entry.formId = field->get<std::uint32_t>(), id = true;
            else if (field->is_string()) {
                const auto value = field->get<std::string>();
                std::size_t used = 0;
                try {
                    entry.formId = static_cast<std::uint32_t>(std::stoul(value, &used, 16));
                    id = used == value.size();
                } catch (...) {}
            }
        }
        if (entry.plugin.empty() || !id || entry.icon.empty()) {
            errors.push_back(item.dump());
            continue;
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

inline std::string WriteList(const std::vector<Entry>& entries, std::string_view comment)
{
    nlohmann::ordered_json icons = nlohmann::ordered_json::array();
    for (const auto& entry : entries) {
        char id[16];
        std::snprintf(id, sizeof(id), "0x%06X", entry.formId);
        nlohmann::ordered_json item{{"plugin", entry.plugin}, {"formId", id}, {"icon", entry.icon}};
        if (!entry.name.empty()) item["_name"] = entry.name;
        icons.push_back(std::move(item));
    }
    // Names from plugins saved in a Windows code page are not UTF-8: dump would throw on the game thread.
    return nlohmann::ordered_json{{"_comment", comment}, {"icons", std::move(icons)}}.dump(2, ' ', false, nlohmann::ordered_json::error_handler_t::replace) + "\n";
}

// Merges lists in order; a later entry for the same plugin + formId replaces the earlier one.
inline std::vector<Entry> Merge(const std::vector<std::vector<Entry>>& lists)
{
    std::vector<Entry> merged;
    for (const auto& list : lists)
        for (const auto& entry : list) {
            const auto same = std::ranges::find_if(merged, [&](const Entry& e) {
                return e.formId == entry.formId && Lower(e.plugin) == Lower(entry.plugin);
            });
            if (same != merged.end()) *same = entry;
            else merged.push_back(entry);
        }
    return merged;
}

// The template's picture name for a member: "Nick Valentine" -> "nick_valentine.png", so a picture saved under that
// name works without editing the list.
inline std::string PlaceholderIcon(std::string_view name)
{
    std::string out;
    for (const unsigned char c : name)
        if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
        else if (!out.empty() && out.back() != '_') out += '_';
    while (!out.empty() && out.back() == '_') out.pop_back();
    return (out.empty() ? "companion" : out) + ".png";
}

// Adds a member to the template unless it already lists them; true when it changed.
inline bool AddToTemplate(std::vector<Entry>& entries, const Entry& member)
{
    if (std::ranges::any_of(entries, [&](const Entry& e) { return e.formId == member.formId && Lower(e.plugin) == Lower(member.plugin); }))
        return false;
    entries.push_back({member.plugin, member.formId, PlaceholderIcon(member.name), member.name});
    return true;
}

// A pool icon nobody holds yet, else any; `seed` picks among them. Empty pool: none.
inline std::optional<std::string> PickRandom(const std::vector<std::string>& pool, const std::set<std::string>& used, std::uint64_t seed)
{
    std::vector<const std::string*> free;
    for (const auto& icon : pool)
        if (!used.contains(Lower(icon))) free.push_back(&icon);
    if (!free.empty()) return *free[seed % free.size()];
    if (pool.empty()) return std::nullopt;
    return pool[seed % pool.size()];
}
}
