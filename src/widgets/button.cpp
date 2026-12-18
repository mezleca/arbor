#include <arbor/widgets/button.hpp>
#include <arbor/imgui/painter.hpp>
#include <arbor/surface.hpp>
#include <arbor/style/theme.hpp>

#include <algorithm>
#include <utility>

using namespace ui;

ButtonWidget::ButtonWidget(std::string text, LayoutSize size) : Widget({}, "Button"), m_text(std::move(text)) {
    set_size(size);
}

void ButtonWidget::apply_theme_defaults(const Theme& theme) {
    Container::apply_theme_defaults(theme);
    style().control(theme).font_size(theme.controls.font_size).cursor(ImGuiMouseCursor_Hand);

    set_highlight_color(theme.controls.hover_color);
}

ButtonWidget& ButtonWidget::set_text(std::string text) {
    if (!m_text.set(std::move(text))) {
        return *this;
    }

    invalidate_measure();
    return *this;
}

ButtonWidget& ButtonWidget::set_text_overflow(TextOverflow overflow) {
    m_text_overflow = overflow;
    return *this;
}

ButtonWidget& ButtonWidget::set_highlight_color(std::optional<Color> color) {
    m_highlight_color = std::move(color);
    refresh_interaction_style();
    return *this;
}

void ButtonWidget::click_event(UiEvent&) {
    constexpr float HoldDuration = 0.04f;
    constexpr float FadeDuration = 0.12f;
    constexpr float FeedbackDuration = HoldDuration + FadeDuration;
    animator().animate().to(m_click_feedback, 1.0f).to(m_click_feedback, 0.0f, {FeedbackDuration, [](float progress) {
                                                                                    const float fade_progress =
                                                                                        (progress * FeedbackDuration -
                                                                                         HoldDuration) /
                                                                                        FadeDuration;
                                                                                    return easing::out_quad(
                                                                                        std::max(0.0f, fade_progress)
                                                                                    );
                                                                                }});

    if (m_on_click) {
        m_on_click();
    }
}

void ButtonWidget::mouse_press_event(UiEvent& event) {
    if (event.target == this && event.button == PointerButton::Left) owning_input_router().set_focus(this);
}

void ButtonWidget::key_press_event(UiEvent& event) {
    if (event.target == this && input_state().focused && (event.key == ImGuiKey_Enter || event.key == ImGuiKey_Space)) {
        event.stop_propagation_and_block_native_input();
        click_event(event);
    }
}

void ButtonWidget::on_measure() {
    m_text.set_font(font(), font_size());
    m_text.set_line_height(computed_style().line_height());

    Container::on_measure();
}

ImVec2 ButtonWidget::measure_content(ImVec2 available) const {
    const ImVec2 size = m_text.text_size();
    const ImVec2 children_size = measure_children(available);
    return {std::max(size.x, children_size.x), std::max(size.y, children_size.y)};
}

Color ButtonWidget::frame_background() const {
    const auto background = background_colors(computed_style());
    if (!m_flash_enabled || !background.flash || m_click_feedback == 0.0f) {
        return background.current;
    }

    return interpolate_color(background.current, *background.flash, m_click_feedback);
}

buttonBackground ButtonWidget::background_colors(const ComputedStyle& current_style) const {
    const Color& background = current_style.background_color().value;
    if (!m_flash_enabled || !m_highlight_color) {
        return {background, std::nullopt};
    }

    if (m_highlight_active) {
        return {*m_highlight_color, std::nullopt};
    }

    return {background, m_highlight_color};
}

void ButtonWidget::update_interaction_style(const Theme& theme) {
    const auto input = subtree_input_state();
    m_flash_enabled = enabled();
    m_highlight_active = input.hovered || input.active;
    m_interaction_border.reset();
    if (m_flash_enabled) {
        if (input.focused || input.active) {
            m_interaction_border = theme.accent_color;
        } else if (input.hovered) {
            m_interaction_border = theme.accent_hover_color;
        }
    }
}

void ButtonWidget::paint_surface(const PaintContext& context) const {
    context.painter.frame_surface(context.rect, context.style, frame_background(), m_interaction_border);
}

void ButtonWidget::paint_content(const PaintContext& context) {
    const Rect content = context.content_rect;
    const ImVec2 text_size = context.painter.to_logical(m_text.text_size());

    const ImVec2 position = {
        content.min.x + (std::max(0.0F, content.size().x - text_size.x) * m_text_alignment.x),
        content.min.y + ((content.size().y - text_size.y) * m_text_alignment.y),
    };
    if (m_text_overflow == TextOverflow::Ellipsis) {
        context.painter.text_ellipsis(
            position, context.style.color().value, m_text, {content.min.x, content.min.y, content.max.x, content.max.y}
        );
    } else {
        context.painter.text(position, context.style.color().value, m_text);
    }
}
