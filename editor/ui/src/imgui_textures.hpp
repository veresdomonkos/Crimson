#pragma once
#include <cstddef>
#include <vector>

#include <imgui.h>

#include <crimson/renderer/resource_handles.hpp>

namespace crimson::editor::ui
{
    // The texture ids ImGui is given, each standing for an engine texture handle. An id is its slot plus 1, so 0 stays ImGui's
    // no texture and the invalid handle, and an id that was never given out finds the invalid handle.
    //
    // A managed texture, like the font atlas, keeps its id until the renderer that made it destroys it. The textures of the
    // images drawn in a frame get ids that EndFrame takes back, so drawing an image needs no registering.
    class ImGuiTextures
    {
    public:
        // The id of a texture for the images of this frame
        [[nodiscard]] ImTextureID Put(TextureHandle texture) { return Add(texture, false); }

        // The id of a texture that ImGui keeps and the renderer destroys
        [[nodiscard]] ImTextureID PutManaged(TextureHandle texture) { return Add(texture, true); }

        // Forgets a managed texture's id, once its texture is destroyed
        void Remove(ImTextureID id)
        {
            if (Slot* slot = Find(id); slot && slot->Managed)
                *slot = Slot{};
        }

        // Takes back the ids of the frame's images, after it is drawn: the editor has no platform windows, so one frame's draw
        // lists are all drawn by then
        void EndFrame()
        {
            for (Slot& slot : m_slots)
            {
                if (!slot.Managed)
                    slot = Slot{};
            }
        }

        [[nodiscard]] TextureHandle Get(ImTextureID id) const
        {
            if (id == 0 || id > m_slots.size())
                return {};

            return m_slots[static_cast<size_t>(id) - 1].Texture;
        }
    private:
        struct Slot
        {
            TextureHandle Texture;
            bool Managed = false;
        };

        Slot* Find(ImTextureID id) { return id != 0 && id <= m_slots.size() ? &m_slots[static_cast<size_t>(id) - 1] : nullptr; }

        ImTextureID Add(TextureHandle texture, bool managed)
        {
            if (!texture)
                return 0;

            // An empty slot is a free one, as a handle that is set is never invalid
            for (size_t index = 0; index < m_slots.size(); ++index)
            {
                if (!m_slots[index].Texture)
                {
                    m_slots[index] = { texture, managed };
                    return index + 1;
                }
            }

            m_slots.push_back({ texture, managed });
            return m_slots.size();
        }

        std::vector<Slot> m_slots;
    };

    // The one table, as ImGui has one context for the editor too
    [[nodiscard]] inline ImGuiTextures& Textures()
    {
        static ImGuiTextures textures;
        return textures;
    }
}
