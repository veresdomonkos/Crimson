#pragma once
#include "crimson/renderer/frame_gpu_data.hpp"
#include "crimson/renderer/frame_recorder.hpp"
#include "crimson/renderer/render_stats.hpp"
#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    // A frame goes:
    //
    //     FrameRecorder frame = renderer.BeginRecording();
    //     const TextureHandle backBuffer = frame.Present(surface, window.PixelSize(), VSync::On);
    //     ... frame.AddPass(...), frame.Lighting() ...
    //     renderer.Submit(std::move(frame));
    class Renderer
    {
    public:
        virtual ~Renderer() = default;

        // Makes no GPU calls, it only hands out the next packet, emptied. There is one per frame in flight, so record and
        // submit one frame at a time: beginning more than kMaxFramesInFlight at once reuses the first one's packet.
        [[nodiscard]] FrameRecorder BeginRecording()
        {
            FramePacket& packet = m_packets.Next();
            packet.Reset();
            return FrameRecorder(packet);
        }

        // Does the frame's GPU work: waits for its slot, uploads, renders, and presents the surfaces the frame named. One
        // that can't be drawn to right now, like that of a minimized window, is left out with the passes to it.
        virtual void Submit(FrameRecorder frame) = 0;

        // Bound in every frame, for the shaders that sample shadows. Call between frames. An invalid handle binds a
        // default texture, which is what to set before the atlas is destroyed.
        virtual void SetShadowAtlas(TextureHandle shadowAtlas) = 0;

        // Stats of the last submitted frame
        [[nodiscard]] RenderStats GetStats() const { return m_lastStats; }
    protected:
        FramePacketRing<kMaxFramesInFlight> m_packets;
        RenderStats m_stats;
        RenderStats m_lastStats;
        FrameGpuData m_gpuData;
        FrameClock m_clock;
    };
}
