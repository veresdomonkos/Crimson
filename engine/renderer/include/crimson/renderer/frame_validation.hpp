#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "crimson/core/log.hpp"
#include "crimson/renderer/frame_recorder.hpp"
#include "crimson/renderer/texture.hpp"

namespace crimson
{
    enum class PassProblemKind : uint8_t
    {
        // What makes a pass impossible to draw, so it is skipped
        NoAttachment,       // names no texture to draw to
        DeadAttachment,     // draws to a texture that was destroyed
        NotAttachable,      // draws to a texture that wasn't made for it
        BackBufferNotAlone, // a window's back buffer is anything but the only texture, in Colors[0], as OpenGL can't combine it
        AttachedTwice,      // draws to one texture as two colors
        SizesDiffer,        // the textures are not all of one size

        // What a pass samples wrongly
        ReadsOwnTarget,  // samples a texture it draws to
        ReadBeforeWrite  // samples a texture that a later pass of the frame writes
    };

    struct PassProblem
    {
        uint32_t Pass = 0;
        TextureHandle Texture; // what it samples, empty for a problem of what it draws to
        PassProblemKind Kind = PassProblemKind::ReadsOwnTarget;
        uint32_t Writer = 0; // the pass that writes the texture

        bool operator==(const PassProblem&) const = default;
    };

    // What the checks need to know of a texture
    struct PassTexture
    {
        TextureInfo Info;
        bool IsBackBuffer = false;
    };

    // Looks up a texture, and gives nothing for one that was destroyed
    template <typename T>
    concept PassTextureLookup = requires(const T& textureOf, TextureHandle handle)
    {
        { textureOf(handle) } -> std::same_as<std::optional<PassTexture>>;
    };

    // What makes the pass impossible to draw, if anything does
    template <PassTextureLookup TextureOf>
    [[nodiscard]] std::optional<PassProblemKind> FindAttachmentProblem(const PassInfo& info, const TextureOf& textureOf)
    {
        const auto attachments = info.Attachments();
        const bool isOnlyOne = std::ranges::count(attachments, TextureHandle{}) == static_cast<std::ptrdiff_t>(attachments.size()) - 1;
        std::optional<TextureInfo> first;

        for (size_t i = 0; i < attachments.size(); ++i)
        {
            if (!attachments[i])
                continue;

            const std::optional<PassTexture> texture = textureOf(attachments[i]);

            if (!texture)
                return PassProblemKind::DeadAttachment;

            if (texture->IsBackBuffer && !(i == 0 && isOnlyOne))
                return PassProblemKind::BackBufferNotAlone;

            // Vulkan draws through a view of one mip level
            if (!HasTextureUsage(texture->Info.Usage, i < kMaxPassColors ? TextureUsage::ColorAttachment : TextureUsage::DepthStencilAttachment)
                || texture->Info.MipLevels > 1)
                return PassProblemKind::NotAttachable;

            if (std::ranges::contains(std::span(attachments).first(i), attachments[i]))
                return PassProblemKind::AttachedTwice;

            if (!first)
                first = texture->Info;

            if (texture->Info.Width != first->Width || texture->Info.Height != first->Height)
                return PassProblemKind::SizesDiffer;
        }

        return first ? std::nullopt : std::optional(PassProblemKind::NoAttachment);
    }

    // Whether a pass of the frame that isn't skipped draws to the back buffer
    template <PassTextureLookup TextureOf>
    [[nodiscard]] bool IsDrawnTo(std::span<const PassRecord> passes, TextureHandle backBuffer, const TextureOf& textureOf)
    {
        return std::ranges::any_of(passes, [&](const PassRecord& pass)
        {
            return pass.GetInfo().Colors[0] == backBuffer && !FindAttachmentProblem(pass.GetInfo(), textureOf);
        });
    }

    template <PassTextureLookup TextureOf>
    void FindPassProblems(std::span<const PassRecord> passes, const TextureOf& textureOf, std::vector<PassProblem>& problems)
    {
        problems.clear();

        const auto writes = [&](uint32_t pass, TextureHandle texture) { return std::ranges::contains(passes[pass].GetInfo().Attachments(), texture); };

        for (uint32_t pass = 0; pass < passes.size(); ++pass)
        {
            const PassInfo& info = passes[pass].GetInfo();

            if (const auto problem = FindAttachmentProblem(info, textureOf))
            {
                problems.push_back({ pass, {}, *problem, pass });
                continue;
            }

            for (const TextureHandle read : info.Reads)
            {
                if (!read)
                    continue;

                if (writes(pass, read))
                {
                    problems.push_back({ pass, read, PassProblemKind::ReadsOwnTarget, pass });
                    continue;
                }

                // Reading what an earlier pass wrote is fine, even if a later one writes it again
                bool writtenBefore = false;
                for (uint32_t earlier = 0; earlier < pass && !writtenBefore; ++earlier)
                    writtenBefore = writes(earlier, read);

                if (writtenBefore)
                    continue;

                for (uint32_t later = pass + 1; later < passes.size(); ++later)
                {
                    if (writes(later, read))
                    {
                        problems.push_back({ pass, read, PassProblemKind::ReadBeforeWrite, later });
                        break;
                    }
                }
            }
        }
    }

    // Checks every frame, and logs each problem the first time it shows up rather than every frame
    class FrameValidator
    {
    public:
        template <PassTextureLookup TextureOf>
        void Check(const FramePacket& packet, const TextureOf& textureOf)
        {
            const std::span<const PassRecord> passes = packet.GetPasses();
            FindPassProblems(passes, textureOf, m_problems);

            for (const PassProblem& problem : m_problems)
            {
                const Reported key{ passes[problem.Pass].GetInfo().Name, problem.Texture, problem.Kind };
                if (std::find(m_reported.begin(), m_reported.end(), key) != m_reported.end())
                    continue;

                m_reported.push_back(key);
                Log(key.Pass, problem.Kind, passes[problem.Writer].GetInfo().Name);
            }
        }
    private:
        static void Log(std::string_view pass, PassProblemKind kind, std::string_view writer)
        {
            switch (kind)
            {
                case PassProblemKind::NoAttachment:       LOG_ERROR("[Render Graph] Pass '{}' is skipped, as it names no texture to draw to", pass); break;
                case PassProblemKind::DeadAttachment:     LOG_ERROR("[Render Graph] Pass '{}' is skipped, as it draws to a texture that was destroyed", pass); break;
                case PassProblemKind::NotAttachable:      LOG_ERROR("[Render Graph] Pass '{}' is skipped, as it draws to a texture that wasn't made as its color or depth attachment", pass); break;
                case PassProblemKind::BackBufferNotAlone: LOG_ERROR("[Render Graph] Pass '{}' is skipped, as a window's back buffer has to be all it draws to, in Colors[0]", pass); break;
                case PassProblemKind::AttachedTwice:      LOG_ERROR("[Render Graph] Pass '{}' is skipped, as it draws to one texture as two colors", pass); break;
                case PassProblemKind::SizesDiffer:        LOG_ERROR("[Render Graph] Pass '{}' is skipped, as the textures it draws to differ in size", pass); break;
                case PassProblemKind::ReadsOwnTarget:     LOG_WARN("[Render Graph] Pass '{}' samples a texture it draws to", pass); break;
                case PassProblemKind::ReadBeforeWrite:    LOG_WARN("[Render Graph] Pass '{}' samples a texture that the later pass '{}' writes", pass, writer); break;
            }
        }

        struct Reported
        {
            // A copy, as it is kept for the rest of the run and a pass's name only has to last its frame
            std::string Pass;
            TextureHandle Texture;
            PassProblemKind Kind;

            bool operator==(const Reported&) const = default;
        };

        std::vector<PassProblem> m_problems;
        std::vector<Reported> m_reported;
    };
}
