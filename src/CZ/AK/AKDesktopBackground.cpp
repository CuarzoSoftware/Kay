#include <CZ/AK/AKDesktopBackground.h>
#include <CZ/AK/AKLog.h>
#include <CZ/AssetBroker/ABCore.h>
#include <CZ/Core/CZColorSchemeMonitor.h>
#include <CZ/XDG/XDGINI.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <pwd.h>
#include <sstream>
#include <unistd.h>

using namespace CZ;
namespace fs = std::filesystem;

static fs::path HomeDir() noexcept
{
    if (const char *home { getenv("HOME") }; home && home[0] == '/')
        return home;

    if (const passwd *pw { getpwuid(getuid()) }; pw && pw->pw_dir)
        return pw->pw_dir;

    return {};
}

fs::path AKDesktopBackground::SettingsPath() noexcept
{
    fs::path dir;

    if (const char *config { getenv("XDG_CONFIG_HOME") }; config && config[0] == '/')
        dir = config;
    else if (const fs::path home { HomeDir() }; !home.empty())
        dir = home / ".config";

    return dir / "cz-desk" / "desk.conf";
}

// $XDG_DATA_HOME, then $XDG_DATA_DIRS (plus /usr/local/share and /usr/share, where Cuarzo installs
// even if the session doesn't list them)
static std::vector<fs::path> DataDirs() noexcept
{
    std::vector<fs::path> dirs;
    const auto add = [&dirs](const fs::path &dir) {
        if (dir.is_absolute() && std::find(dirs.begin(), dirs.end(), dir) == dirs.end())
            dirs.push_back(dir);
    };

    if (const char *home { getenv("XDG_DATA_HOME") }; home && home[0] == '/')
        add(home);
    else if (const fs::path home { HomeDir() }; !home.empty())
        add(home / ".local" / "share");

    if (const char *list { getenv("XDG_DATA_DIRS") }; list && list[0])
    {
        std::stringstream ss { list };
        std::string dir;

        while (std::getline(ss, dir, ':'))
            if (!dir.empty())
                add(fs::path(dir).lexically_normal());
    }

    add("/usr/local/share/");
    add("/usr/share/");
    return dirs;
}

std::vector<fs::path> AKDesktopBackground::WallpaperDirs() noexcept
{
    std::vector<fs::path> dirs;
    std::error_code ec;

    for (const auto &data : DataDirs())
        for (const fs::path &dir : { data / "cz-desk" / "Wallpapers", data / "backgrounds" })
            if (fs::is_directory(dir, ec))
                dirs.push_back(dir);

    return dirs;
}

bool AKDesktopBackground::IsWallpaper(const fs::path &path) noexcept
{
    if (path.empty())
        return false;

    const fs::path file { path.lexically_normal() };

    for (const auto &dir : WallpaperDirs())
    {
        const fs::path rel { file.lexically_relative(dir.lexically_normal()) };

        if (!rel.empty() && *rel.begin() != "..")
            return true;
    }

    return false;
}

std::pair<std::string, AKDesktopBackground::Version> AKDesktopBackground::SplitName(const fs::path &path) noexcept
{
    const std::string stem { path.stem().string() };
    std::string lower { stem };
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c){ return char(std::tolower(c)); });

    static const std::pair<const char *, Version> suffixes[] {
        { "_day", Version::Day }, { "_night", Version::Night }, { "_light", Version::Day }, { "_dark", Version::Night } };

    for (const auto &[suffix, version] : suffixes)
    {
        const std::string_view s { suffix };

        if (lower.size() > s.size() && lower.ends_with(s))
            return { stem.substr(0, stem.size() - s.size()), version };
    }

    return { stem, Version::Still };
}

std::pair<fs::path, fs::path> AKDesktopBackground::DefaultPictures() noexcept
{
    std::error_code ec;

    for (const auto &data : DataDirs())
    {
        const fs::path dir { data / "cz-desk" / "Wallpapers" };
        const fs::path day { dir / "Cuarzo_day.jpg" }, night { dir / "Cuarzo_night.jpg" };

        if (fs::is_regular_file(day, ec))
            return { day, fs::is_regular_file(night, ec) ? night : fs::path() };
    }

    return {};
}

const fs::path &AKDesktopBackground::PictureFor(const fs::path &day, const fs::path &night, Appearance appearance, CZColorScheme scheme) noexcept
{
    if (night.empty())
        return day;

    switch (appearance)
    {
    case Appearance::Day:   return day;
    case Appearance::Night: return night;
    default:                return scheme == CZColorScheme::Dark ? night : day;
    }
}

static CZColorScheme DesktopScheme() noexcept
{
    if (auto monitor { CZColorSchemeMonitor::GetOrMake() })
        return monitor->colorScheme();

    return CZColorScheme::Light;
}

static bool ParseColor(std::string hex, SkColor &out) noexcept
{
    if (!hex.empty() && hex.front() == '#')
        hex.erase(0, 1);

    if (hex.size() != 6 || !std::all_of(hex.begin(), hex.end(), [](unsigned char c){ return std::isxdigit(c); }))
        return false;

    out = 0xFF000000 | SkColor(std::strtoul(hex.c_str(), nullptr, 16));
    return true;
}

AKDesktopBackground AKDesktopBackground::Load(std::optional<CZColorScheme> scheme) noexcept
{
    AKDesktopBackground bg;
    bg.scheme = scheme ? *scheme : DesktopScheme();

    // Until one is chosen: the one installed with Cuarzo
    std::tie(bg.dayPicture, bg.nightPicture) = DefaultPictures();

    const fs::path path { SettingsPath() };
    std::error_code ec;
    std::shared_ptr<XDGINI> ini;

    if (fs::is_regular_file(path, ec))
        ini = XDGINI::LoadFile(path);

    auto group { ini ? ini->find("Background") : decltype(ini->end()){} };

    if (ini && group != ini->end())
    {
        const auto value = [&group](const char *key) -> const std::string * {
            auto it { group->second.find(key) };
            return it == group->second.end() ? nullptr : &it->second;
        };

        // A picture chosen: its night one only if it has one
        if (auto v { value("Picture") })
        {
            bg.dayPicture = *v;
            bg.nightPicture.clear();

            if (auto night { value("NightPicture") })
                bg.nightPicture = *night;
        }

        if (auto v { value("Appearance") })
            bg.appearance = *v == "Day" ? Appearance::Day : *v == "Night" ? Appearance::Night : Appearance::Automatic;

        if (auto v { value("UsePicture") })
            bg.usePicture = !(*v == "false" || *v == "0");

        if (auto v { value("Fit") })
            bg.fit = *v == "Contain" ? AKPicture::Fit::Contain : *v == "Fill" ? AKPicture::Fit::Fill : AKPicture::Fit::Cover;

        if (auto v { value("Color") }; v && !ParseColor(*v, bg.color))
            AKLog(CZWarning, CZLN, "Invalid background color '{}' in {}", *v, path.string());
    }

    if (bg.usePicture)
        bg.picture = PictureFor(bg.dayPicture, bg.nightPicture, bg.appearance, bg.scheme);

    return bg;
}

bool AKDesktopBackground::stale() const noexcept
{
    return usePicture && !nightPicture.empty() && appearance == Appearance::Automatic && DesktopScheme() != scheme;
}

bool AKDesktopBackground::save() const noexcept
{
    const fs::path path { SettingsPath() };
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);

    // The other groups as they are (Desk's), this one replaced where it was (or added first)
    std::vector<std::string> before, after;
    bool found { false }, inside { false };

    if (std::ifstream in { path }; in)
    {
        for (std::string line; std::getline(in, line);)
        {
            std::string trimmed { line };
            trimmed.erase(0, trimmed.find_first_not_of(" \t"));

            if (!trimmed.empty() && trimmed.front() == '[')
            {
                inside = trimmed.starts_with("[Background]");

                if (inside)
                {
                    found = true;
                    continue;
                }
            }

            if (inside)
                continue;

            (found ? after : before).push_back(line);
        }
    }

    char hex[8];
    std::snprintf(hex, sizeof(hex), "#%06X", unsigned(color & 0xFFFFFF));
    std::string group { "[Background]\n" };
    group += "Picture=" + dayPicture.string() + '\n';

    if (!nightPicture.empty())
        group += "NightPicture=" + nightPicture.string() + '\n';

    group += std::string("Appearance=") + (appearance == Appearance::Day ? "Day" : appearance == Appearance::Night ? "Night" : "Automatic") + '\n';
    group += std::string("UsePicture=") + (usePicture ? "true" : "false") + '\n';
    group += std::string("Fit=") + (fit == AKPicture::Fit::Contain ? "Contain" : fit == AKPicture::Fit::Fill ? "Fill" : "Cover") + '\n';
    group += std::string("Color=") + hex + '\n';

    // Aside first, then renamed over it: never half written (Desk reads it when it changes)
    const fs::path tmp { path.string() + ".bg.tmp" };
    {
        std::ofstream out { tmp, std::ios::trunc };

        if (!out)
        {
            AKLog(CZError, CZLN, "Can't write {}", tmp.string());
            return false;
        }

        if (!found)
        {
            out << group << '\n';

            for (const auto &line : before)
                out << line << '\n';
        }
        else
        {
            for (const auto &line : before)
                out << line << '\n';

            out << group;

            // Its blank line before the next group
            if (!after.empty() && !after.front().empty())
                out << '\n';

            for (const auto &line : after)
                out << line << '\n';
        }

        if (!out.flush())
        {
            AKLog(CZError, CZLN, "Can't write {}", tmp.string());
            fs::remove(tmp, ec);
            return false;
        }
    }

    fs::rename(tmp, path, ec);

    if (ec)
    {
        AKLog(CZError, CZLN, "Can't save {}: {}", path.string(), ec.message());
        fs::remove(tmp, ec);
        return false;
    }

    return true;
}

std::shared_ptr<RImage> AKDesktopBackground::image(SkISize area, SkBitmap *pixels) const noexcept
{
    if (pixels)
        pixels->reset();

    if (picture.empty())
        return nullptr;

    // The same image for everything showing it (the desktop, the lock screen, Launchpad…) on a
    // screen of that size, through the AssetBroker. Its pixels are only read here
    if (!pixels)
        if (auto ab { ABCore::GetOrMake() })
            if (auto image { ab->picture(picture, area, fit) })
                return image;

    return AKPicture::Load(picture, area, fit, pixels);
}
