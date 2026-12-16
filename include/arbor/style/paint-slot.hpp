#pragma once

#include "style.hpp"
#include "../layout/geometry.hpp"
#include "../imgui/painter.hpp"

#include <functional>

namespace ui {
    struct PaintContext {
        /// converts screen bounds to logical coordinates before vertex transforms
        PaintContext(Rect screen_rect, Rect screen_content_rect, Painter painter, const ComputedStyle& style);

        Rect rect;
        // excludes the owning node's padding and borders even in decoration slots
        Rect content_rect;
        Painter painter;
        // uses the slot's style in before and after callbacks
        const ComputedStyle& style;
    };

    class PaintSlot final {
    public:
        using DrawCallback = std::function<void(const PaintContext&)>;

        PaintSlot(void* change_owner, Style::ChangeCallback change_callback);

        Style& style() {
            return m_style;
        }

        const Style& style() const {
            return m_style;
        }

        PaintSlot& set_draw_callback(DrawCallback callback);

    private:
        friend class StyledNode;

        void paint(Painter painter, Rect rect, Rect content_rect);

        Style m_style;
        DrawCallback m_draw_callback;
    };
} // namespace ui
