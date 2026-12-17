#include <CZ/AK/AKDesktopBackground.h>
#include <CZ/AK/AKLog.h>
#include <CZ/AssetBroker/ABCore.h>
#include <CZ/XDG/XDGINI.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <pwd.h>
#include <unistd.h>

using namespace CZ;
namespace fs = std::filesystem;

fs::path AKDesktopBackground::SettingsPath() noexcept
{
    fs::path dir;

    if (const char *config { getenv("XDG_CONFIG_HOME") }; config && config[0] == '/')
        dir = config;
    else if (const char *home { getenv("HOME") }; home && home[0] == '/')
        dir = fs::path(home) / ".config";
    else if (const passwd *pw { getpwuid(getuid()) }; pw && pw->pw_dir)
        dir = fs::path(pw->pw_dir) / ".config";

    return dir / "cz-desk" / "desk.conf";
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

AKDesktopBackground AKDesktopBackground::Load() noexcept
{
    AKDesktopBackground bg;
    const fs::path path { SettingsPath() };
    std::error_code ec;

    if (!fs::is_regular_file(path, ec))
        return bg;

    auto ini { XDGINI::LoadFile(path) };

    if (!ini)
        return bg;

    auto group { ini->find("Background") };

    if (group == ini->end())
        return bg;

    const auto value = [&group](const char *key) -> const std::string * {
        auto it { group->second.find(key) };
        return it == group->second.end() ? nullptr : &it->second;
    };

    bool usePicture { true };

    if (auto v { value("Picture") })
        bg.picture = *v;

    if (auto v { value("UsePicture") })
        usePicture = !(*v == "false" || *v == "0");

    if (auto v { value("Fit") })
        bg.fit = *v == "Contain" ? AKPicture::Fit::Contain : *v == "Fill" ? AKPicture::Fit::Fill : AKPicture::Fit::Cover;

    if (auto v { value("Color") }; v && !ParseColor(*v, bg.color))
        AKLog(CZWarning, CZLN, "Invalid background color '{}' in {}", *v, path.string());

    if (!usePicture)
        bg.picture.clear();

    return bg;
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
