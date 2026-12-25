#pragma once

#include "crimson/renderer/resource_handles.hpp"

namespace crimson
{
    // What a window is drawn to, from Desktop::OpenWindow. It only names things of the graphics backend, and is good while
    // its window is open.
    class Surface
    {
    public:
        Surface(SurfaceHandle handle, TextureHandle backBuffer) : m_handle(handle), m_backBuffer(backBuffer) {}

        [[nodiscard]] SurfaceHandle Handle() const { return m_handle; }
    private:
        friend class FrameRecorder; // whose Present is the only way to the back buffer

        SurfaceHandle m_handle;
        TextureHandle m_backBuffer;
    };
}
