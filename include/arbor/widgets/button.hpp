#pragma once

#include "text-value.hpp"
#include "text.hpp"
#include "widget.hpp"
#include "../style/motion.hpp"
#include "../style/widget-style.hpp"

#include <functional>
#include <imgui.h>
#include <optional>
#include <utility>

namespace ui {
    struct ButtonStyle {
        std::optional<Color> hover_background;
        std::optional<Color> pressed_background;
        std::optional<Color> hover_border;
        std::optional<Color> focus_border;
        std::optional<Color> flash;
        TransitionSpec transition{};
        float flash_hold = 0.04f;
        TransitionSpec flash_decay{0.12f, easing::out_quad};

        static ButtonStyle from_theme(const Theme& theme);
    };

    struct ButtonAppearance {
        Color background;
        Color border;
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

        ButtonWidget& set_widget_style(std::optional<ButtonStyle> style);
        const ButtonStyle& widget_style() const;

        /// runs after scheduling any configured click feedback.
        ButtonWidget& on_click(std::function<void()> callback) {
            m_on_click = std::move(callback);
            return *this;
        }

    protected:
        void apply_theme_defaults(const Theme& theme) override;
        virtual ButtonStyle default_widget_style(const Theme& theme) const;
        virtual ButtonAppearance resolve_appearance(const ComputedStyle& base) const;
        void on_update(float dt) override;
        void click_event(UiEvent&) override;
        void mouse_press_event(UiEvent& event) override;
        void key_press_event(UiEvent& event) override;
        void on_measure() override;
        ImVec2 measure_content(ImVec2 available) const override;

    private:
        void paint_surface(const PaintContext& context) const override;
        void paint_content(const PaintContext& context) override;

        TextValue m_text;
        std::function<void()> m_on_click;
        ImVec2 m_text_alignment{0.5F, 0.5F};
        TextOverflow m_text_overflow = TextOverflow::Clip;
        WidgetStyle<ButtonStyle> m_widget_style;
        StyleMotion<Color> m_background;
        StyleMotion<Color> m_border;
        StylePulse m_flash;
    };

} // namespace ui
