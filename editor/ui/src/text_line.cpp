#include "text_line.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

#include <imgui_internal.h>

namespace crimson::editor::ui
{
    ImVec4 LineClip(float right) { return ImVec4(-FLT_MAX, -FLT_MAX, right, FLT_MAX); }

    void DrawShortenedText(ImDrawList* drawList, ImVec2 at, float right, std::string_view text, ImU32 color)
    {
        if (text.empty())
            return;

        const char* begin = text.data();
        const char* end = begin + text.size();
        ImFont* font = ImGui::GetFont();
        const float size = ImGui::GetFontSize();
        right = std::max(right, at.x);
        const ImVec4 clip = LineClip(right);

        ImGui::LogRenderedText(&at, begin, end);

        if (ImGui::CalcTextSize(begin, end).x <= right - at.x)
        {
            drawList->AddText(font, size, at, color, begin, end, 0.0f, &clip);
            return;
        }

        const ImFontBaked* baked = ImGui::GetFontBaked();
        const float ellipsisWidth = const_cast<ImFontBaked*>(baked)->GetCharAdvance(font->EllipsisChar) * (size / baked->Size);

        const char* shownEnd = begin;
        const float shownWidth = font->CalcTextSizeA(size, std::max(right - ellipsisWidth - at.x, 1.0f), 0.0f, begin, end, &shownEnd).x;

        drawList->AddText(font, size, at, color, begin, shownEnd, 0.0f, &clip);
        font->RenderChar(drawList, size, ImVec2(std::trunc(at.x + shownWidth), std::trunc(at.y)), color, font->EllipsisChar, &clip);
    }

    // Where the letter after `at` starts, and the letter before it
    static size_t NextLetter(std::string_view text, size_t at)
    {
        do
            ++at;
        while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80);

        return at;
    }

    static size_t PreviousLetter(std::string_view text, size_t at)
    {
        do
            --at;
        while (at > 0 && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80);

        return at;
    }

    // How much of the start fits, and at least one letter, or nothing would be left of the name
    static size_t FittingStart(std::string_view text, float width, const std::function<float(std::string_view)>& measure)
    {
        size_t length = NextLetter(text, 0);
        while (length < text.size() && measure(text.substr(0, NextLetter(text, length))) <= width)
            length = NextLetter(text, length);

        return length;
    }

    static bool IsBreak(std::string_view text, size_t at)
    {
        const auto isCapital = [](char letter) { return letter >= 'A' && letter <= 'Z'; };
        const char before = text[at - 1];

        return before == ' ' || before == '_' || before == '-' || (isCapital(text[at]) && !isCapital(before));
    }

    static std::string_view Trimmed(std::string_view text)
    {
        return text.substr(0, text.find_last_not_of(' ') + 1);
    }

    static std::string ShortenedInTheMiddle(std::string_view text, float width, const std::function<float(std::string_view)>& measure)
    {
        constexpr std::string_view kDots = "\xE2\x80\xA6";
        const float room = (width - measure(kDots)) * 0.5f;

        size_t tail = PreviousLetter(text, text.size());
        while (tail > 0 && measure(text.substr(PreviousLetter(text, tail))) <= room)
            tail = PreviousLetter(text, tail);

        const std::string end = std::string(kDots) + std::string(text.substr(tail));

        size_t head = 0;
        while (head < tail && measure(std::string(text.substr(0, NextLetter(text, head))) + end) <= width)
            head = NextLetter(text, head);

        return std::string(text.substr(0, head)) + end;
    }

    std::vector<std::string> WrapName(std::string_view text, float width, int lines, const std::function<float(std::string_view)>& measure)
    {
        std::vector<std::string> wrapped;

        while (!text.empty() && static_cast<int>(wrapped.size()) < lines)
        {
            if (measure(text) <= width)
            {
                wrapped.emplace_back(text);
                break;
            }

            if (static_cast<int>(wrapped.size()) + 1 == lines)
            {
                wrapped.push_back(ShortenedInTheMiddle(text, width, measure));
                break;
            }

            const size_t fits = FittingStart(text, width, measure);
            size_t length = fits;

            for (size_t at = std::min(fits, text.size() - 1); at > 0; --at)
            {
                if (IsBreak(text, at) && measure(Trimmed(text.substr(0, at))) >= width * 0.5f)
                {
                    length = at;
                    break;
                }
            }

            wrapped.emplace_back(Trimmed(text.substr(0, length)));

            text.remove_prefix(length);
            text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
        }

        return wrapped;
    }

    void DrawWrappedName(ImDrawList* drawList, ImVec2 at, float width, float lineHeight, int lines, std::string_view text, ImU32 color)
    {
        const float top = at.y + std::round((lineHeight - ImGui::GetFontSize()) * 0.5f);
        const auto measure = [](std::string_view line) { return ImGui::CalcTextSize(line.data(), line.data() + line.size()).x; };

        const std::vector<std::string> wrapped = WrapName(text, width, lines, measure);

        for (size_t index = 0; index < wrapped.size(); ++index)
        {
            const std::string& line = wrapped[index];
            const ImVec2 position(std::round(at.x + std::max(0.0f, (width - measure(line)) * 0.5f)), top + lineHeight * static_cast<float>(index));
            drawList->AddText(position, color, line.data(), line.data() + line.size());
        }
    }

    int ForWrappedLines(std::string_view text, float width, const std::function<void(const char* begin, const char* end)>& line)
    {
        const char* at = text.data();
        const char* end = at + text.size();
        int lines = 0;

        while (at < end)
        {
            const char* breakAt = ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), at, end, width);
            if (breakAt == at && *at != '\n')
                ++breakAt;

            line(at, breakAt);
            ++lines;

            // The line break or the spaces it broke at
            at = breakAt;
            while (at < end && *at == ' ')
                ++at;

            if (at < end && *at == '\n')
                ++at;
        }

        return std::max(lines, 1);
    }

}
