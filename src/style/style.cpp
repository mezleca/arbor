#include <arbor/style/style.hpp>

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <variant>

using namespace ui;

static BoxInsets nonnegative_insets(BoxInsets value) {
    return {std::max(0.0F, value.left), std::max(0.0F, value.top), std::max(0.0F, value.right), std::max(0.0F, value.bottom)};
}

Style& Style::font(FontReference value) {
    if (m_font == value) return *this;

    m_font = value;
    notify_change(true);
    return *this;
}

Style& Style::font_weight(std::optional<FontWeight> value) {
    if (m_font_weight == value) return *this;

    m_font_weight = value;
    notify_change(true);
    return *this;
}

Style& Style::font_slant(std::optional<FontSlant> value) {
    if (m_font_slant == value) return *this;

    m_font_slant = value;
    notify_change(true);
    return *this;
}

Style& Style::font_size(float value) {
    value = std::max(0.0F, value);
    if (m_font_size == value) return *this;

    m_font_size = value;
    notify_change(true);
    return *this;
}

Style& Style::padding(BoxInsets value) {
    return set_value(&Style::m_padding, nonnegative_insets(value));
}

Style& Style::margin(BoxInsets value) {
    return set_value(&Style::m_margin, nonnegative_insets(value));
}

Style& Style::set_inset(Value<BoxInsets> ComputedStyle::* member, float BoxInsets::* field, float value) {
    BoxInsets insets = (this->*member).value;
    insets.*field = value;
    return set_value(member, nonnegative_insets(insets));
}

Style& Style::padding_left(float value) {
    return set_inset(&Style::m_padding, &BoxInsets::left, value);
}

Style& Style::padding_top(float value) {
    return set_inset(&Style::m_padding, &BoxInsets::top, value);
}

Style& Style::padding_right(float value) {
    return set_inset(&Style::m_padding, &BoxInsets::right, value);
}

Style& Style::padding_bottom(float value) {
    return set_inset(&Style::m_padding, &BoxInsets::bottom, value);
}

Style& Style::margin_left(float value) {
    return set_inset(&Style::m_margin, &BoxInsets::left, value);
}

Style& Style::margin_top(float value) {
    return set_inset(&Style::m_margin, &BoxInsets::top, value);
}

Style& Style::margin_right(float value) {
    return set_inset(&Style::m_margin, &BoxInsets::right, value);
}

Style& Style::margin_bottom(float value) {
    return set_inset(&Style::m_margin, &BoxInsets::bottom, value);
}

Style& Style::line_height(float value) {
    return set_value(&Style::m_line_height, std::max(0.0F, value));
}

Style& Style::box_sizing(BoxSizing value) {
    return set_property(&Style::m_box_sizing, value);
}

Style& Style::overflow(Overflow value) {
    return set_property(&Style::m_overflow, value);
}

Style& Style::size(LayoutSize value, TransitionSpec transition) {
    m_size_transition = transition;
    return set_property(&Style::m_size, value);
}

Style& Style::width(LayoutAxis value, TransitionSpec transition) {
    return size({value, m_size.height}, transition);
}

Style& Style::height(LayoutAxis value, TransitionSpec transition) {
    return size({m_size.width, value}, transition);
}

Style& Style::rotation(float value) {
    return set_value(&Style::m_rotation, std::isfinite(value) ? value : 0.0F, false);
}

Style& Style::scale(ImVec2 value) {
    value = {std::isfinite(value.x) ? value.x : 1.0F, std::isfinite(value.y) ? value.y : 1.0F};
    return set_value(&Style::m_scale, value, false);
}

Style& Style::scale(float value) {
    return scale({value, value});
}

Style& Style::alpha(float value) {
    return set_property(&Style::m_alpha, std::clamp(value, 0.0F, 1.0F), false);
}

Style& Style::cursor(ImGuiMouseCursor value) {
    return set_property(&Style::m_cursor, value, false);
}

Style& Style::control(const Theme& theme) {
    return control(theme, theme.metrics.frame_padding);
}

Style& Style::control(const Theme& theme, ImVec2 padding) {
    return color(theme.text_color)
        .background_color(theme.controls.background_color)
        .border_color(theme.controls.border_color)
        .padding(BoxInsets{padding.x, padding.y})
        .border(BorderEdge{theme.controls.border_thickness, BorderType::Solid})
        .border_radius(theme.controls.rounding);
}

Style& Style::color(Color value) {
    return set_value(&Style::m_color, std::move(value), false);
}

Style& Style::background_color(Color value) {
    return set_value(&Style::m_background_color, std::move(value), false);
}

Style& Style::border_color(Color value) {
    return set_value(&Style::m_border_color, std::move(value), false);
}

Style& Style::border_radius(float value) {
    return set_property(&Style::m_border_radius, std::max(0.0f, value), false);
}

Style& Style::border_thickness(float value) {
    value = std::max(0.0F, value);
    FloatValue ComputedStyle::* const sizes[] = {
        &Style::m_border_left_size,
        &Style::m_border_top_size,
        &Style::m_border_right_size,
        &Style::m_border_bottom_size,
    };
    for (auto size : sizes) {
        set_value(size, value);
    }
    return *this;
}

Style& Style::border_style(BorderType value) {
    BorderTypes types = m_border_types;
    BorderType BorderTypes::* const members[] = {
        &BorderTypes::left,
        &BorderTypes::top,
        &BorderTypes::right,
        &BorderTypes::bottom,
    };
    for (auto member : members) {
        if (types.*member != BorderType::None) types.*member = value;
    }
    return set_property(&Style::m_border_types, types);
}

Style& Style::border(BorderEdge all) {
    return border(BorderEdges{all, all, all, all});
}

Style& Style::border(BorderEdges edges) {
    border_left(edges.left.size, edges.left.type);
    border_top(edges.top.size, edges.top.type);
    border_right(edges.right.size, edges.right.type);
    return border_bottom(edges.bottom.size, edges.bottom.type);
}

Style&
Style::set_border_edge(FloatValue ComputedStyle::* size, BorderType BorderTypes::* type, float value, BorderType border_type) {
    BorderTypes types = m_border_types;
    types.*type = border_type;
    set_property(&Style::m_border_types, types);
    return set_value(size, std::max(0.0F, value));
}

Style& Style::border_left(float size, BorderType type) {
    return set_border_edge(&Style::m_border_left_size, &BorderTypes::left, size, type);
}

Style& Style::border_top(float size, BorderType type) {
    return set_border_edge(&Style::m_border_top_size, &BorderTypes::top, size, type);
}

Style& Style::border_right(float size, BorderType type) {
    return set_border_edge(&Style::m_border_right_size, &BorderTypes::right, size, type);
}

Style& Style::border_bottom(float size, BorderType type) {
    return set_border_edge(&Style::m_border_bottom_size, &BorderTypes::bottom, size, type);
}

Style& Style::box_shadow(BoxShadow value) {
    value.blur = std::max(0.0F, value.blur);

    if (value.color.gradient() == nullptr) {
        ImVec4 solid = value.color.rgba();
        solid.w = std::clamp(solid.w, 0.0F, 1.0F);
        value.color = solid;
    }

    return set_value(&Style::m_box_shadow, std::move(value), false);
}

Style& Style::blur(int value) {
    return set_property(&Style::m_blur, std::clamp(value, 0, MAX_BLUR_STRENGTH), false);
}

Style& Style::drop_shadow(DropShadow value) {
    const ImVec4 color = value.color.rgba();
    value.blur = std::max(0.0f, value.blur);
    value.color = ImVec4{color.x, color.y, color.z, std::clamp(color.w, 0.0f, 1.0f)};
    return set_property(&Style::m_drop_shadow, std::move(value), false);
}

Style& Style::scrollbar(const Theme::Scrollbar& value) {
    return scrollbar_size(value.size)
        .scrollbar_rounding(value.rounding)
        .scrollbar_minimum_grab_size(value.minimum_grab_size)
        .scrollbar_grab_rounding(value.grab_rounding)
        .scrollbar_background_color(value.background_color)
        .scrollbar_grab_color(value.grab_color)
        .scrollbar_grab_hovered_color(value.grab_hovered_color)
        .scrollbar_grab_active_color(value.grab_active_color);
}

Style& Style::scrollbar_size(float value) {
    return set_property(&Style::m_scrollbar_size, std::max(0.0F, value));
}

Style& Style::scrollbar_rounding(float value) {
    return set_property(&Style::m_scrollbar_rounding, std::max(0.0f, value), false);
}

Style& Style::scrollbar_minimum_grab_size(float value) {
    return set_property(&Style::m_scrollbar_minimum_grab_size, std::max(1.0f, value), false);
}

Style& Style::scrollbar_grab_rounding(float value) {
    return set_property(&Style::m_scrollbar_grab_rounding, std::max(0.0f, value), false);
}

Style& Style::scrollbar_background_color(Color value) {
    return set_value(&Style::m_scrollbar_background_color, std::move(value), false);
}

Style& Style::scrollbar_grab_color(Color value) {
    return set_value(&Style::m_scrollbar_grab_color, std::move(value), false);
}

Style& Style::scrollbar_grab_hovered_color(Color value) {
    return set_value(&Style::m_scrollbar_grab_hovered_color, std::move(value), false);
}

Style& Style::scrollbar_grab_active_color(Color value) {
    return set_value(&Style::m_scrollbar_grab_active_color, std::move(value), false);
}
