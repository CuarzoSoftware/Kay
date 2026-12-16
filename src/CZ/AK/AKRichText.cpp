#include <CZ/AK/AKRichText.h>
#include <algorithm>

using namespace CZ;

void AKRichText::add(std::string_view what, const AKCharStyle &style) noexcept
{
    if (lines.empty())
        lines.emplace_back();

    if (what.empty())
        return;

    text += what;
    lines.insert(lines.end(), size_t(std::count(what.begin(), what.end(), '\n')), AKLineStyle(lines.back()));

    if (!runs.empty() && runs.back().style == style)
        runs.back().length += what.size();
    else
        runs.push_back({ what.size(), style });
}

void AKRichText::normalize() noexcept
{
    size_t at { 0 };
    std::vector<Run> fixed;

    for (Run &run : runs)
    {
        run.length = std::min(run.length, text.size() - at);
        at += run.length;

        if (run.length == 0)
            continue;

        if (!fixed.empty() && fixed.back().style == run.style)
            fixed.back().length += run.length;
        else
            fixed.push_back(std::move(run));
    }

    if (at < text.size())
    {
        if (!fixed.empty() && fixed.back().style == AKCharStyle())
            fixed.back().length += text.size() - at;
        else
            fixed.push_back({ text.size() - at, {} });
    }

    runs = std::move(fixed);
    lines.resize(size_t(std::count(text.begin(), text.end(), '\n')) + 1);
}
