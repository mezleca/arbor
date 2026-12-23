#include <arbor/widgets/dropdown.hpp>
#include <arbor/layout/layer-container.hpp>

#include <arbor/style/theme.hpp>
#include <arbor/surface.hpp>
#include <arbor/widgets/button.hpp>
#include <arbor/widgets/text.hpp>

#include <algorithm>
#include <imgui.h>
#include <utility>

using namespace ui;

DropdownStyle DropdownStyle::from_theme(const Theme& theme) {
    return {
        .hover_background = theme.controls.hover_color,
        .active_background = theme.controls.active_color,
        .selected_option_background = theme.controls.active_color,
    };
}

class ui::DropdownBody final : public LayerContainer {
public:
    explicit DropdownBody(DropdownWidget& owner);

    void rebuild_options();

private:
    bool paint() override;
    void on_layout() override;
    void apply_theme_defaults(const Theme& theme) override;
    void on_update(float dt) override;

    DropdownWidget& m_owner;
};

class ui::DropdownOptionNode final : public ButtonWidget {
public:
    DropdownOptionNode(DropdownWidget& owner, std::size_t index)
        : ButtonWidget(owner.m_options[index].label, {grow(), fit()}), m_owner(owner), m_index(index) {
        set_type_name("DropdownOption");
        set_text_alignment({0.0F, 0.5F});
        refresh();

        on_click([this] {
            if (m_owner.is_open()) {
                // return focus to the trigger before selection closes the popup
                m_owner.owning_input_router().set_focus(&m_owner.trigger());
                m_owner.select_value(m_owner.m_options[m_index].value);
            }
        });
    }

    void refresh() {
        const auto& option = m_owner.m_options[m_index];
        set_text(option.label);
        set_enabled(option.enabled);
        set_tooltip(option.description);
    }

    bool accepts_input() const override {
        return m_owner.is_open() && ButtonWidget::accepts_input();
    }

protected:
    void apply_theme_defaults(const Theme& theme) override {
        ButtonWidget::apply_theme_defaults(theme);
        style()
            .font_size(0.0f)
            .color(theme.text_color)
            .background_color(theme.transparent)
            .padding({10.0F, 4.0F})
            .border(BorderEdge{0.0F, BorderType::None})
            .border_radius(0.0f)
            .cursor(ImGuiMouseCursor_Hand);
    }

    ButtonAppearance resolve_appearance(const ComputedStyle& base) const override {
        auto appearance = ButtonWidget::resolve_appearance(base);
        const auto input = input_state();
        const auto& selected_background = m_owner.widget_style().selected_option_background;
        if (selected_background && enabled() && !input.hovered && !input.active && !input.focused &&
            m_index < m_owner.m_options.size() && m_owner.m_options[m_index].value == m_owner.m_value.value()) {
            appearance.background = *selected_background;
        }
        return appearance;
    }

private:
    DropdownWidget& m_owner;
    std::size_t m_index;
};

class ui::DropdownTrigger final : public Widget {
public:
    explicit DropdownTrigger(DropdownWidget& owner) : Widget("trigger", "DropdownTrigger"), m_owner(owner) {
        set_size({grow(), fit()});
    }

private:
    std::string_view preview() const {
        const DropdownOption* selected = m_owner.selected_option();
        return selected == nullptr ? std::string_view(m_owner.m_placeholder) : std::string_view(selected->label);
    }

    void on_measure() override {
        if (!children().empty()) {
            Container::on_measure();
            return;
        }
        const std::string_view text = preview();
        const ImVec2 text_size = ImGui::CalcTextSize(text.data(), text.data() + text.size());
        set_measured_content_size(
            {text_size.x + (DropdownWidget::ARROW_SIZE.x * dpi_scale()) + ImGui::GetStyle().ItemInnerSpacing.x,
             std::max(text_size.y, DropdownWidget::ARROW_SIZE.y * dpi_scale())}
        );
    }

    void click_event(UiEvent& event) override {
        if (event.button != PointerButton::Left || event.target != this) {
            return;
        }

        if (m_owner.is_open()) {
            m_owner.close();
            if (m_owner.m_body->native_popup_open()) return;
        }
        m_owner.open();
    }

    void paint_content(const PaintContext& context) override {
        if (!children().empty()) return;
        const Color& text_color = context.style.color().value;
        const std::string_view text = preview();
        const ImVec2 text_size = context.painter.text_size(text);
        const Rect content = context.content_rect;

        context.painter.text({content.min.x, content.min.y + ((content.size().y - text_size.y) * 0.5F)}, text_color, text);

        context.painter.triangle(
            {content.max.x - (DropdownWidget::ARROW_SIZE.x * 0.5f), content.min.y + (content.size().y * 0.5f)},
            DropdownWidget::ARROW_SIZE, text_color, m_owner.is_open() ? TriangleDirection::Up : TriangleDirection::Down
        );
    }

    Color background(const ComputedStyle& base) const {
        const auto input = subtree_input_state();
        const bool active = m_owner.is_open() || input.active;
        if (enabled()) {
            const auto& colors = m_owner.widget_style();
            if (active && colors.active_background) return *colors.active_background;
            if (input.hovered && colors.hover_background) return *colors.hover_background;
        }
        return base.background_color().value;
    }

    void on_update(float dt) override {
        const auto transition = m_owner.widget_style().transition;
        m_background.update(background(computed_style()), transition, dt);
    }

    void paint_surface(const PaintContext& context) const override {
        const Color current = m_background.sample(background(context.style), m_owner.widget_style().transition);
        context.painter.frame_surface(context.rect, context.style, current);
    }

    DropdownWidget& m_owner;
    StyleMotion<Color> m_background;
};

DropdownBody::DropdownBody(DropdownWidget& owner) : LayerContainer("body", LayerMode::Popup, "DropdownBody"), m_owner(owner) {
    set_layout({.size = {px(0.0F), fit()}, .in_flow = false});
    set_spacing(0.0F);
    fade_out();

    m_owner.m_header = &add<Container>("header");
    m_owner.m_option_list = &add<Container>("options");
    m_owner.m_footer = &add<Container>("footer");

    for (Container* part : {m_owner.m_header, m_owner.m_option_list, m_owner.m_footer}) {
        part->set_input_mode(InputMode::None);
        part->set_size({grow(), fit()});
    }

    m_owner.m_header->set_visible(false);
    m_owner.m_footer->set_visible(false);
}

void DropdownBody::on_layout() {
    LayerContainer::on_layout();
    assign_size({m_owner.m_trigger->layout().size().x, layout().size().y});
}

void DropdownBody::apply_theme_defaults(const Theme& theme) {
    style()
        .color(theme.text_color)
        .background_color(theme.controls.background_color)
        .border(BorderEdge{theme.controls.border_thickness, BorderType::Solid})
        .border_color(theme.controls.border_color)
        .border_radius(theme.controls.rounding)
        .padding({});
}

void DropdownBody::rebuild_options() {
    const auto live_count = std::ranges::count(m_owner.m_option_list->children(), false, &Node::removal_pending);
    if (static_cast<std::size_t>(live_count) == m_owner.m_options.size()) {
        for (const auto& child : m_owner.m_option_list->children()) {
            if (child->removal_pending()) continue;

            static_cast<DropdownOptionNode&>(*child).refresh();
        }
        return;
    }

    m_owner.m_option_list->clear();
    for (std::size_t index = 0; index < m_owner.m_options.size(); ++index) {
        m_owner.m_option_list->add<DropdownOptionNode>(m_owner, index);
    }
}

bool DropdownBody::paint() {
    if (m_owner.m_visibility == DropdownVisibility::Closed) {
        return LayerContainer::paint();
    }

    const Rect trigger_rect = m_owner.m_trigger->layout().visual_rect();
    const ImVec2 position = {trigger_rect.min.x, trigger_rect.max.y + (DropdownWidget::POPUP_GAP * dpi_scale())};

    // shrink the option list to fit below its trigger
    assign_size({layout().size().x, std::min(layout().size().y, std::max(0.0f, viewport_work_area().max.y - position.y))});
    set_popup_position(position);
    if (LayerContainer::paint()) {
        const Rect body_rect = layout().visual_rect();

        // block clicks behind the dropdown without intercepting its options
        owning_input_router().register_blocker(*this, body_rect);
        return true;
    }

    if (m_owner.is_open()) m_owner.close();
    return false;
}

void DropdownBody::on_update(float) {
    if (m_owner.m_visibility != DropdownVisibility::Closing || opacity() > VISIBILITY_OPACITY_THRESHOLD) {
        return;
    }

    m_owner.finish_close();
}

const DropdownOption* DropdownWidget::find_option(std::string_view option_value) const {
    const auto option = std::ranges::find(m_options, option_value, &DropdownOption::value);
    return option == m_options.end() ? nullptr : &*option;
}

const DropdownOption* DropdownWidget::selected_option() const {
    return find_option(m_value.value());
}

void DropdownWidget::open() {
    if (m_visibility == DropdownVisibility::Open) {
        return;
    }

    option_list();
    m_visibility = DropdownVisibility::Open;
    m_body->open_popup();

    m_body->set_input_enabled(true);
    m_body->fade_in({TRANSITION_DURATION, easing::linear});
}

void DropdownWidget::close() {
    if (m_visibility != DropdownVisibility::Open) {
        return;
    }

    m_visibility = DropdownVisibility::Closing;
    auto& router = owning_input_router();
    if (m_body->contains(router.focused_node())) router.set_focus(m_trigger);

    // keep the body registered during fade-out while disabling selection
    m_body->set_input_enabled(true);
    m_body->fade_out({TRANSITION_DURATION, easing::linear});
}

void DropdownWidget::finish_close() {
    m_visibility = DropdownVisibility::Closed;
    m_body->close_popup();
    m_body->set_input_enabled(false);
}

DropdownWidget::DropdownWidget(
    WidgetValue<std::string> value, std::vector<DropdownOption> options, std::string label, LabelPlacement placement,
    std::string id
)
    : Widget(std::move(id), "Dropdown"), m_value(std::move(value)), m_options(std::move(options)) {
    set_size({fit(), fit()});

    m_label_node = &add<TextWidget>("");
    m_label_node->set_visible(false);
    m_trigger = &add<DropdownTrigger>(*this);
    m_body = &add<DropdownBody>(*this);
    m_body->set_input_enabled(false);
    set_label(std::move(label), placement);
}

void DropdownWidget::event(UiEvent& event) {
    if (event.type == EventType::KeyDown) {
        if (handle_key_press(event)) {
            event.stop_propagation_and_block_native_input();
        }
        return;
    }

    const bool pressed = event.type == EventType::PointerDown;
    if (!pressed && event.type != EventType::PointerUp) return;

    const bool on_trigger = event.target == m_trigger;
    if (pressed && on_trigger) {
        owning_input_router().set_focus(m_trigger);
    }

    if (on_trigger || event.target == this || m_option_list->contains(event.target)) {
        event.block_native_input();
    }
}

bool DropdownWidget::handle_key_press(const UiEvent& event) {
    // ignore keyboard broadcasts when focus is outside the dropdown
    if (!contains(owning_input_router().focused_node())) {
        return false;
    }

    switch (event.key) {
        case ImGuiKey_Escape:
            if (!is_open()) {
                return false;
            }

            close();
            return true;

        case ImGuiKey_DownArrow:
        case ImGuiKey_UpArrow:
            if (event.target != m_trigger && !m_option_list->contains(event.target)) {
                return false;
            }

            if (!is_open()) open();
            navigate(event.key == ImGuiKey_DownArrow ? 1 : -1);
            return true;

        case ImGuiKey_Enter:
            if (event.target != m_trigger) {
                return false;
            }

            open();
            navigate(1);
            return true;

        default:
            return false;
    }
}

void DropdownWidget::apply_theme_defaults(const Theme& theme) {
    Container::apply_theme_defaults(theme);
    m_widget_style.set_default(DropdownStyle::from_theme(theme));

    style()
        .font_size(theme.controls.font_size)
        .color(theme.text_color)
        .background_color(theme.transparent)
        .border_color(theme.controls.border_color)
        .border(BorderEdge{0.0F, BorderType::None})
        .border_radius(theme.controls.rounding)
        .border_thickness(theme.controls.border_thickness)
        .padding({});

    m_label_spacing = {theme.metrics.item_inner_spacing.x, theme.metrics.item_spacing.y};
    update_label_layout();
    m_label_node->style().color(theme.text_color);
    m_trigger->style().control(theme).cursor(ImGuiMouseCursor_Hand);
}

DropdownWidget& DropdownWidget::set_widget_style(std::optional<DropdownStyle> style) {
    m_widget_style.set_override(std::move(style));
    return *this;
}

const DropdownStyle& DropdownWidget::widget_style() const {
    return m_widget_style.get();
}

DropdownWidget& DropdownWidget::set_label(std::string label, LabelPlacement placement) {
    m_label_node->set_visible(!label.empty());
    m_label_node->set_text(std::move(label));
    m_label_placement = placement;
    update_label_layout();
    return *this;
}

void DropdownWidget::update_label_layout() {
    set_content_alignment({0.0F, m_label_placement == LabelPlacement::Inline ? 0.5F : 0.0F});
    set_label_layout(m_label_placement, m_label_spacing);
}

bool DropdownWidget::select_value(std::string_view value) {
    const DropdownOption* option = find_option(value);
    if (option == nullptr || !option->enabled) {
        return false;
    }

    close();
    const bool changed = m_value.set(option->value);
    if (changed) {
        invalidate_measure();
        notify_change();
    }
    if (!removal_pending() && m_on_select) m_on_select();
    return changed;
}

DropdownWidget& DropdownWidget::on_select(std::function<void()> callback) {
    m_on_select = std::move(callback);
    return *this;
}

DropdownWidget& DropdownWidget::set_placeholder(std::string placeholder) {
    if (m_placeholder == placeholder) {
        return *this;
    }

    m_placeholder = std::move(placeholder);
    invalidate_measure();
    return *this;
}

DropdownWidget& DropdownWidget::set_options(std::vector<DropdownOption> options) {
    if (m_options == options) {
        return *this;
    }

    m_options = std::move(options);
    if (m_options_built) m_body->rebuild_options();
    invalidate_measure();
    return *this;
}

Widget& DropdownWidget::trigger() {
    return *m_trigger;
}

Container& DropdownWidget::body() {
    return *m_body;
}

const Widget& DropdownWidget::trigger() const {
    return *m_trigger;
}

const Container& DropdownWidget::body() const {
    return *m_body;
}

Container& DropdownWidget::header() {
    m_header->set_visible(true);
    return *m_header;
}

Container& DropdownWidget::footer() {
    m_footer->set_visible(true);
    return *m_footer;
}

Container& DropdownWidget::option_list() {
    return const_cast<Container&>(std::as_const(*this).option_list());
}

const Container& DropdownWidget::option_list() const {
    if (!m_options_built) {
        m_body->rebuild_options();
        m_options_built = true;
    }
    return *m_option_list;
}

void DropdownWidget::navigate(int direction) {
    const auto& rows = option_list().children();
    const int count = static_cast<int>(rows.size());
    int current = direction > 0 ? -1 : count;
    for (int index = 0; index < count; ++index) {
        if (rows[index]->input_state().focused) current = index;
    }
    for (int step = 0; step < count; ++step) {
        current = (current + direction + count) % count;
        if (rows[current]->accepts_input() && owning_input_router().set_focus(rows[current].get())) return;
    }
}

void DropdownWidget::on_update(float) {
    if (m_display_value == m_value.value()) return;
    m_display_value = m_value.value();
    invalidate_measure();
}
