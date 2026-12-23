#include <arbor/widgets/button.hpp>
#include <arbor/imgui/painter.hpp>
#include <arbor/surface.hpp>
#include <arbor/style/theme.hpp>

#include <algorithm>
#include <utility>

using namespace ui;

ButtonStyle ButtonStyle::from_theme(const Theme& theme) {
    return {
        .hover_background = theme.controls.hover_color,
        .pressed_background = theme.controls.hover_color,
        .hover_border = theme.accent_hover_color,
        .focus_border = theme.accent_color,
        .flash = theme.controls.hover_color,
    };
}

ButtonWidget::ButtonWidget(std::string text, LayoutSize size) : Widget({}, "Button"), m_text(std::move(text)) {
    set_size(size);
}

void ButtonWidget::apply_theme_defaults(const Theme& theme) {
    Container::apply_theme_defaults(theme);
    style().control(theme).font_size(theme.controls.font_size).cursor(ImGuiMouseCursor_Hand);

    m_widget_style.set_default(default_widget_style(theme));
}

ButtonStyle ButtonWidget::default_widget_style(const Theme& theme) const {
    return ButtonStyle::from_theme(theme);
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

ButtonWidget& ButtonWidget::set_widget_style(std::optional<ButtonStyle> style) {
    m_widget_style.set_override(std::move(style));
    return *this;
}

const ButtonStyle& ButtonWidget::widget_style() const {
    return m_widget_style.get();
}

void ButtonWidget::click_event(UiEvent&) {
    const auto& appearance = widget_style();
    m_flash.play(appearance.flash_hold, appearance.flash_decay);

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

ButtonAppearance ButtonWidget::resolve_appearance(const ComputedStyle& base) const {
    ButtonAppearance appearance{base.background_color().value, base.border_color().value, std::nullopt};
    if (enabled()) {
        const auto input = subtree_input_state();
        const auto& colors = widget_style();
        if (!input.hovered && !input.active) appearance.flash = colors.flash;
        if (input.active && colors.pressed_background) {
            appearance.background = *colors.pressed_background;
        } else if (input.hovered && colors.hover_background) {
            appearance.background = *colors.hover_background;
        }
        if ((input.focused || input.active) && colors.focus_border) {
            appearance.border = *colors.focus_border;
        } else if (input.hovered && colors.hover_border) {
            appearance.border = *colors.hover_border;
        }
    }
    return appearance;
}

void ButtonWidget::on_update(float dt) {
    const auto transition = widget_style().transition;
    const auto target = resolve_appearance(computed_style());
    m_background.update(target.background, transition, dt);
    m_border.update(target.border, transition, dt);
    m_flash.update(dt);
}

void ButtonWidget::paint_surface(const PaintContext& context) const {
    auto appearance = resolve_appearance(context.style);
    const auto& colors = widget_style();
    appearance.background = m_background.sample(appearance.background, colors.transition);
    appearance.border = m_border.sample(appearance.border, colors.transition);
    if (appearance.flash && m_flash.value() > 0.0f) {
        appearance.background = interpolate_color(appearance.background, *appearance.flash, m_flash.value());
    }
    context.painter.frame_surface(context.rect, context.style, appearance.background, appearance.border);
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
