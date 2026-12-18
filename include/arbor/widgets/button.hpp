#pragma once

#include "text-value.hpp"
#include "text.hpp"
#include "widget.hpp"

#include <functional>
#include <imgui.h>
#include <optional>
#include <utility>

namespace ui {
    struct buttonBackground {
        Color current;
        std::optional<Color> flash;
    };

    class ButtonWidget : public Widget {
    public:
        /// an empty label leaves the content area available for composed child widgets
        explicit ButtonWidget(std::string text = {}, LayoutSize size = {fit(), fit()});
        const std::string& text() const {
            return m_text.str();
        }

        ButtonWidget& set_text_alignment(ImVec2 alignment) {
            m_text_alignment = alignment;
            return *this;
        }

        ButtonWidget& set_text(std::string text);
        ButtonWidget& set_text_overflow(TextOverflow overflow);

        /// sets the shared hover and press color and the peak color of the click flash. pass nullopt to disable all three.
        ButtonWidget& set_highlight_color(std::optional<Color> color);

        /// runs after the click feedback is scheduled and before that animation advances.
        ButtonWidget& on_click(std::function<void()> callback) {
            m_on_click = std::move(callback);
            return *this;
        }

    protected:
        void apply_theme_defaults(const Theme& theme) override;
        void update_interaction_style(const Theme& theme) override;
        void click_event(UiEvent&) override;
        void mouse_press_event(UiEvent& event) override;
        void key_press_event(UiEvent& event) override;
        void on_measure() override;
        ImVec2 measure_content(ImVec2 available) const override;

        Color frame_background() const;

        /// chooses the background for the current input state and an optional click flash color.
        virtual buttonBackground background_colors(const ComputedStyle& style) const;

    private:
        void paint_surface(const PaintContext& context) const override;
        void paint_content(const PaintContext& context) override;

        TextValue m_text;
        std::function<void()> m_on_click;
        ImVec2 m_text_alignment{0.5F, 0.5F};
        TextOverflow m_text_overflow = TextOverflow::Clip;
        std::optional<Color> m_highlight_color;
        std::optional<Color> m_interaction_border;
        bool m_highlight_active = false;
        bool m_flash_enabled = false;
        float m_click_feedback = 0.0f;
    };

} // namespace ui
