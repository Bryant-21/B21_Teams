#include "pch.h"
#include "CompanionIcons.h"

#include "fusionframework/PluginToml.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <wincodec.h>
#include <wrl/client.h>

namespace b21teams::icons {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Microsoft::WRL::ComPtr;

// Data/F4SE/Plugins: B21_Teams/Icons/Curated.json ships with the mod, B21_Teams/Icons/FO76/ holds pictures from the
// player's own install; B21_Teams_Icons/ holds the player's and other mods' lists and images, outside the folder an
// update replaces; the ledger keeps the random picks.
// List paths are UTF-8 text.
fs::path PathOf(std::string_view text) { return fs::path(std::u8string(text.begin(), text.end())); }
std::string TextOf(const fs::path& path)
{
    const auto text = path.generic_u8string();
    return {text.begin(), text.end()};
}

fs::path Plugins() { return fusionframework::config::PluginTomlPath("B21_Teams").parent_path(); }
fs::path CuratedFile() { return Plugins() / "B21_Teams" / "Icons" / "Curated.json"; }
fs::path PoolDir() { return Plugins() / "B21_Teams" / "Icons" / "FO76"; }
fs::path CustomDir() { return Plugins() / "B21_Teams_Icons"; }
fs::path LedgerFile() { return Plugins() / "B21_Teams_IconLedger.json"; }
// Outside CustomDir, so it is never read as a list.
fs::path TemplateFile() { return Plugins() / "B21_Teams_Icons_Generated_DoNotEdit.json"; }
constexpr std::string_view kLedgerComment =
    "B21_Teams' random icon picks, one per companion; paths are relative to Data/F4SE/Plugins. Delete a line for a new pick.";
constexpr std::string_view kTemplateComment =
    "Written by B21_Teams: every team member so far. B21_Teams overwrites this file; copy it into the B21_Teams_Icons "
    "folder under a new name, put a picture there for each icon name (or change the names), and set Portrait source to Custom.";

struct Image {
    fs::file_time_type stamp;
    std::shared_ptr<const Pixels> pixels;
};
struct State {
    Clock::time_point next{};
    std::map<RE::TESFormID, fs::path> curated, custom;
    std::vector<std::string> pool;  // relative to Plugins()
    std::vector<Entry> ledger;      // icons relative to Plugins()
    std::map<fs::path, Image> images;
};
State state;

std::optional<std::string> ReadText(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

std::vector<Entry> ReadList(const fs::path& file)
{
    const auto text = ReadText(file);
    if (!text) return {};
    std::vector<std::string> errors;
    auto entries = ParseList(*text, errors);
    static std::set<std::string> told;  // the lists are read again every five seconds
    for (const auto& error : errors)
        if (const auto line = TextOf(file.filename()) + ": skipped " + error; told.insert(line).second) spdlog::warn("companion icons: {}", line);
    return entries;
}

// Plugin + formId to the loaded form; images resolved against the list's folder.
std::map<RE::TESFormID, fs::path> Resolve(const std::vector<Entry>& entries, const fs::path& folder)
{
    std::map<RE::TESFormID, fs::path> resolved;
    for (const auto& entry : entries)
        if (const auto id = forms::LookupFormID(entry.formId, entry.plugin))
            resolved[id] = (folder / PathOf(entry.icon)).lexically_normal();
    return resolved;
}

void Refresh()
{
    const auto now = Clock::now();
    if (now < state.next) return;
    state.next = now + std::chrono::seconds(5);
    std::error_code error;
    state.curated = Resolve(ReadList(CuratedFile()), CuratedFile().parent_path());
    std::vector<fs::path> customFiles;
    for (const auto& item : fs::directory_iterator(CustomDir(), error))
        if (item.is_regular_file(error) && Lower(TextOf(item.path().extension())) == ".json") customFiles.push_back(item.path());
    std::ranges::sort(customFiles);
    std::vector<std::vector<Entry>> lists;
    for (const auto& file : customFiles) lists.push_back(ReadList(file));
    state.custom = Resolve(Merge(lists), CustomDir());
    state.pool.clear();
    for (const auto& item : fs::directory_iterator(PoolDir(), error)) {
        const auto extension = Lower(TextOf(item.path().extension()));
        if (item.is_regular_file(error) && (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp"))
            state.pool.push_back(TextOf(item.path().lexically_relative(Plugins())));
    }
    std::ranges::sort(state.pool);
    state.ledger = ReadList(LedgerFile());
}

// The image fitted into kSide square, centred, straight alpha.
std::shared_ptr<const Pixels> Decode(const fs::path& file)
{
    static ComPtr<IWICImagingFactory> factory;
    if (!factory) {
        (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // already initialised on the game thread is fine
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return nullptr;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter, output;
    ComPtr<IWICBitmapScaler> scaler;
    UINT width{}, height{};
    if (FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || !width || !height ||
        FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        return nullptr;
    const double scale = static_cast<double>(kSide) / std::max(width, height);
    const UINT w = std::max(1U, static_cast<UINT>(std::lround(width * scale))), h = std::max(1U, static_cast<UINT>(std::lround(height * scale)));
    // The scaler hands 32bppRGBA back as BGRA, so the last step converts to RGBA again.
    if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(converter.Get(), w, h, WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateFormatConverter(&output)) ||
        FAILED(output->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        return nullptr;
    std::vector<unsigned char> fitted(std::size_t(w) * h * 4);
    if (FAILED(output->CopyPixels(nullptr, w * 4, static_cast<UINT>(fitted.size()), fitted.data()))) return nullptr;
    auto pixels = std::make_shared<Pixels>();
    const UINT left = (kSide - w) / 2, top = (kSide - h) / 2;
    for (UINT y = 0; y < h; ++y)
        std::memcpy(pixels->data() + (std::size_t(top + y) * kSide + left) * 4, fitted.data() + std::size_t(y) * w * 4, std::size_t(w) * 4);
    return pixels;
}

std::shared_ptr<const Pixels> Load(const fs::path& file)
{
    std::error_code error;
    const auto stamp = fs::last_write_time(file, error);
    if (error) return nullptr;
    auto& image = state.images[file];
    if (image.stamp != stamp) {
        image = {stamp, Decode(file)};
        if (!image.pixels) spdlog::warn("companion icons: could not read {}", TextOf(file));
    }
    return image.pixels;
}

// The member's base NPC by its defining plugin, so the pick holds in every save; none for a generated actor.
std::optional<Entry> KeyOf(RE::Actor& actor)
{
    auto* npc = actor.GetNPC();
    if (npc && (npc->formID >> 24) == 0xFF) npc = npc->GetRootFaceNPC();
    if (!npc || (npc->formID >> 24) == 0xFF) return std::nullopt;
    const auto* file = npc->GetFile(0);
    if (!file) return std::nullopt;
    const bool light = (npc->formID >> 24) == 0xFE;
    return Entry{file->filename, npc->formID & (light ? 0xFFFu : 0xFFFFFFu), {}, std::string(actor.GetDisplayFullName())};
}

void WriteFile(const fs::path& file, const std::vector<Entry>& entries, std::string_view comment)
{
    const auto temporary = fs::path(file).concat(".tmp");
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << WriteList(entries, comment);
        if (!out) return spdlog::warn("companion icons: could not write {}", TextOf(file));
    }
    std::error_code error;
    fs::rename(temporary, file, error);
    if (error) spdlog::warn("companion icons: could not write {}: {}", TextOf(file), error.message());
}

std::shared_ptr<const Pixels> RandomIcon(RE::Actor& actor)
{
    const auto key = KeyOf(actor);
    const auto same = [&](const Entry& e) { return key && e.formId == key->formId && Lower(e.plugin) == Lower(key->plugin); };
    if (const auto held = std::ranges::find_if(state.ledger, same); held != state.ledger.end())
        if (auto pixels = Load(Plugins() / PathOf(held->icon))) return pixels;
    std::set<std::string> used;
    for (const auto& entry : state.ledger) used.insert(Lower(entry.icon));
    static std::mt19937_64 random{std::random_device{}()};
    const auto pick = PickRandom(state.pool, used, key ? random() : actor.formID);
    if (!pick) return nullptr;
    if (key) {
        std::erase_if(state.ledger, same);
        state.ledger.push_back({key->plugin, key->formId, *pick, key->name});
        WriteFile(LedgerFile(), state.ledger, kLedgerComment);
    }
    return Load(Plugins() / PathOf(*pick));
}
}

std::shared_ptr<const Pixels> For(RE::Actor& actor, Source source, bool cse)
{
    if (source != Source::Rendered) Refresh();
    const auto listed = [&](const std::map<RE::TESFormID, fs::path>& list) -> std::shared_ptr<const Pixels> {
        const auto* npc = actor.GetNPC();
        const auto* root = npc ? npc->GetRootFaceNPC() : nullptr;
        for (const auto* base : {npc, root})
            if (base)
                if (const auto found = list.find(base->formID); found != list.end())
                    if (auto pixels = Load(found->second)) return pixels;
        return nullptr;
    };
    if (source == Source::Custom)
        if (auto pixels = listed(state.custom)) return pixels;
    if (cse)
        if (auto pixels = CseFor(actor)) return pixels;
    if (source == Source::Rendered) return nullptr;
    if (source == Source::Curated)
        if (auto pixels = listed(state.curated)) return pixels;
    return RandomIcon(actor);
}

void Note(RE::Actor& actor)
{
    static std::optional<std::vector<Entry>> members;
    if (!members) members = ReadList(TemplateFile());
    if (const auto key = KeyOf(actor); key && AddToTemplate(*members, *key)) WriteFile(TemplateFile(), *members, kTemplateComment);
}

bool HasCurated()
{
    static const bool has = [] {
        std::vector<std::string> errors;
        const auto text = ReadText(CuratedFile());
        return text && !ParseList(*text, errors).empty();
    }();
    return has;
}
}
