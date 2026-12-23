#include <arbor/diagnostics/inspector.hpp>
#include <arbor/diagnostics/profiler.hpp>
#include <arbor/imgui/painter.hpp>
#include <arbor/layout/resizable-container.hpp>
#include <arbor/layout/tree-container.hpp>
#include <arbor/layout/virtual-layout.hpp>
#include <arbor/resources/svg.hpp>
#include <arbor/resources/texture-registry.hpp>
#include <arbor/runtime.hpp>
#include <arbor/surface.hpp>
#include <arbor/widgets/button.hpp>
#include <arbor/widgets/checkbox.hpp>
#include <arbor/widgets/color-picker.hpp>
#include <arbor/widgets/context-menu.hpp>
#include <arbor/widgets/dropdown.hpp>
#include <arbor/widgets/number-input.hpp>
#include <arbor/widgets/text.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <ranges>
#include <unordered_map>
#include <unordered_set>

using namespace ui;

static constexpr const char* sizing[] = {"content-box", "border-box"};
static constexpr const char* overflow[] = {"visible", "hidden", "clip"};

enum class ui::inspectorPickMode : uint8_t {
    Idle,
    Picking,
    AwaitingRelease
};

enum class inspectorTab {
    Properties,
    Profiling,
    Highlight
};

struct inspectorRow {
    uint64_t identity;
    int depth;
    std::string label;
    bool has_children;
    bool expanded;
    bool visible;

    bool operator==(const inspectorRow&) const = default;
};

struct inspectorVisibleRow {
    TreeContainer* node;
    uint64_t last_frame;
    inspectorRow model;
};

struct highlightOptions {
    bool show_rect = false;
    bool show_padding = false;
    bool show_anchor = false;
    bool show_origin = false;
    Color anchor_color = rgb(0.26f, 0.59f, 0.98f);
    Color origin_color = rgb(1.0f, 0.25f, 0.25f);
    int marker_thickness = 1;
};

class ui::inspectorPanel {
public:
    VirtualLayout* tree = nullptr;
    Container* details = nullptr;
    ButtonWidget* inspect = nullptr;
    std::array<ButtonWidget*, 3> tabs{};
    TextWidget* profile_text = nullptr;
    TextWidget* profile_labels = nullptr;
    ContextMenuWidget* node_menu = nullptr;
    uint64_t menu_target = 0;
    inspectorTab tab = inspectorTab::Properties;
    std::unordered_set<uint64_t> expanded;
    std::vector<inspectorRow> rows;
    std::unordered_map<size_t, inspectorVisibleRow> visible_rows;
    uint64_t tree_frame = 0;
    bool tree_dirty = true;
    bool details_dirty = true;
    std::unordered_map<uint64_t, highlightOptions> highlights;
    float tree_refresh = 0.0f;
    float profile_refresh = 0.0f;

    void forget_subtree(const Node& node) {
        const auto id = node.identity();
        expanded.erase(id);
        highlights.erase(id);
        if (const auto cached = visible_rows.find(id); cached != visible_rows.end()) {
            tree->remove(*cached->second.node);
            visible_rows.erase(cached);
        }
        for (const auto& child : node.children()) {
            forget_subtree(*child);
        }
    }
};

static Color inspector_tint(const Color& base, float opacity) {
    auto color = base.rgba();
    color.w = opacity;
    return Color(color);
}

class inspectorAction : public ButtonWidget {
public:
    using ButtonWidget::ButtonWidget;

protected:
    void apply_theme_defaults(const Theme& theme) override {
        ButtonWidget::apply_theme_defaults(theme);
        style().background_color(theme.transparent).border_thickness(0.0f).border_radius(3.0f).padding({4.0f, 2.0f});
    }

    ButtonStyle default_widget_style(const Theme& theme) const override {
        auto appearance = ButtonStyle::from_theme(theme);
        const Color highlight = inspector_tint(theme.text_color, 0.12f);
        appearance.hover_background = highlight;
        appearance.pressed_background = highlight;
        appearance.flash = highlight;
        return appearance;
    }
};

class inspectorSectionHeader final : public inspectorAction {
    using inspectorAction::inspectorAction;

    void apply_theme_defaults(const Theme& theme) override {
        inspectorAction::apply_theme_defaults(theme);
        style().background_color(inspector_tint(theme.accent_color, 0.12f));
    }

    ButtonStyle default_widget_style(const Theme& theme) const override {
        auto appearance = ButtonStyle::from_theme(theme);
        const Color highlight = inspector_tint(theme.accent_color, 0.20f);
        appearance.hover_background = highlight;
        appearance.pressed_background = highlight;
        appearance.flash = highlight;
        return appearance;
    }
};

class inspectorIconButton final : public inspectorAction {
public:
    inspectorIconButton(Texture* texture, const char* fallback)
        : inspectorAction("", {px(24), px(22)}), m_texture(texture), m_fallback(fallback) {}

private:
    void apply_theme_defaults(const Theme& theme) override {
        inspectorAction::apply_theme_defaults(theme);
        style().padding({0.0f, 0.0f});
    }

    ButtonStyle default_widget_style(const Theme& theme) const override {
        auto appearance = ButtonStyle::from_theme(theme);
        appearance.hover_background.reset();
        appearance.pressed_background.reset();
        appearance.flash.reset();
        return appearance;
    }

    void paint_content(const PaintContext& context) override {
        const auto center = context.rect.center();
        const auto* current_theme = theme();
        const auto& tint = current_theme != nullptr && subtree_input_state().hovered ? current_theme->controls.mark_color
                                                                                     : context.style.color().value;
        if (m_texture == nullptr) {
            const auto size = context.painter.text_size(m_fallback);
            context.painter.text({center.x - size.x * 0.5f, center.y - size.y * 0.5f}, tint, m_fallback);
            return;
        }

        const auto icon = Rect::from_position_size({center.x - 8.0f, center.y - 8.0f}, {16.0f, 16.0f});
        context.painter.image(m_texture->get(context.painter.to_screen(icon).size()), icon, {}, {1.0f, 1.0f}, tint);
    }

    Texture* m_texture;
    const char* m_fallback;
};

static Container& add_row(Container& parent, std::string id) {
    auto& row = parent.add<Container>(std::move(id), StackDirection::Horizontal);
    row.set_size({grow(), fit()});
    row.set_spacing(4.0f);
    return row;
}

template <typename Builder>
static void add_section(Container& parent, std::string label, Builder build) {
    auto& section = parent.add<Container>("inspector-section");
    section.set_size({grow(), fit()});
    section.set_spacing(6.0f);

    auto& toggle = section.add<inspectorSectionHeader>("+  " + label, LayoutSize{grow(), px(22)});
    toggle.set_id("inspector-section-header");
    toggle.set_text_alignment(Anchor::Center);

    auto& body = section.add<Container>("inspector-section-body");
    body.set_size({grow(), fit()});
    body.set_spacing(8.0f);
    body.style().padding({8.0f, 6.0f});
    body.set_visible(false);

    toggle.on_click([&body, &toggle, label = std::move(label), build = std::move(build)] {
        const bool open = !body.visible();
        if (open) {
            build(body);
        } else {
            body.clear();
        }
        body.set_visible(open);
        toggle.set_text((open ? "-  " : "+  ") + label);
    });
}

static Node* find_node(Node& root, uint64_t identity) {
    if (root.removal_pending()) return nullptr;
    if (root.identity() == identity) return &root;

    for (const auto& child : root.children()) {
        if (auto* found = find_node(*child, identity)) return found;
    }
    return nullptr;
}

static bool is_node_visible(const Node& node) {
    if (!node.visible() || node.removal_pending()) return false;

    const auto* styled = dynamic_cast<const StyledNode*>(&node);
    return styled == nullptr || styled->visually_visible();
}

static Node* pick_visible_node(Node& node, ImVec2 position) {
    if (!is_node_visible(node)) return nullptr;

    const auto bounds = node.layout().visual_rect();
    const bool inside = bounds.valid() && bounds.contains(position);
    if (const auto* container = dynamic_cast<const Container*>(&node); !inside && container != nullptr) {
        const auto scroll_limit = container->scroll().max();
        if (scroll_limit.x > 0.0f || scroll_limit.y > 0.0f || container->computed_style().overflow() != Overflow::Visible) {
            return nullptr;
        }
    }

    const auto* tree = dynamic_cast<const TreeContainer*>(&node);
    if (tree == nullptr || tree->is_open()) {
        for (const auto& child : node.children() | std::views::reverse) {
            if (auto* hit = pick_visible_node(*child, position)) return hit;
        }
    }

    return inside && dynamic_cast<const StyledNode*>(&node) != nullptr ? &node : nullptr;
}

Node* Inspector::pick_node(ImVec2 position) const {
    return pick_visible_node(m_target.root(), position);
}

static void
collect_rows(const Node& node, int depth, const std::unordered_set<uint64_t>& open_nodes, std::vector<inspectorRow>& rows) {
    if (node.removal_pending()) return;

    const bool has_children = std::ranges::any_of(node.children(), [](const auto& child) { return !child->removal_pending(); });
    const bool expanded = has_children && open_nodes.contains(node.identity());
    const auto name = node.id().empty() ? std::string(node.type_name()) : std::format("{} · {}", node.type_name(), node.id());
    rows.push_back({node.identity(), depth, name, has_children, expanded, node.visible()});

    if (expanded) {
        for (const auto& child : node.children())
            collect_rows(*child, depth + 1, open_nodes, rows);
    }
}

template <typename Setter>
static void add_checkbox(Container& parent, std::string label, bool initial, Setter setter) {
    auto& control = parent.add<CheckboxWidget>(WidgetValue<bool>{bool(initial)}, std::move(label));
    control.set_label_clickable(true);
    control.on_change([&control, setter = std::move(setter)] { setter(control.checked()); });
}

template <typename T, typename Setter>
static void add_number(Container& parent, std::string label, T initial, Setter setter, T minimum = {}, T maximum = {}) {
    auto& control = parent.add<NumberInputWidget<T>>(WidgetValue<T>{T(initial)}, std::move(label));
    control.set_size({grow(), px(25)});
    control.set_thumb_size(6.0f);
    control.field().style().border_thickness(0.0f).border_radius(3.0f).padding({6.0f, 3.0f});
    if (minimum < maximum) {
        control.set_range(minimum, maximum).set_mode(NumberInputMode::Slider).set_flags(ImGuiSliderFlags_AlwaysClamp);
    } else {
        control.clear_range().set_mode(NumberInputMode::Input);
    }
    control.on_change([&control, setter = std::move(setter)] { setter(control.value()); });
}

template <typename Setter>
static void add_point(Container& parent, std::string label, ImVec2 initial, Setter setter) {
    auto& title = parent.add<TextWidget>(label);
    title.set_size({grow(), fit()});
    title.set_alignment(Anchor::Center);

    auto& row = add_row(parent, std::move(label));
    row.set_spacing(12.0f);
    add_number(row, "x", initial.x, [setter](float value) { setter(0, value); });
    add_number(row, "y", initial.y, [setter](float value) { setter(1, value); });
}

template <typename Setter>
static void add_color(Container& parent, std::string label, const Color& initial, Setter setter) {
    auto& control = parent.add<ColorPickerWidget>(WidgetValue<Color>{Color(initial)}, std::move(label), LabelPlacement::Inline);
    control.on_change([&control, setter = std::move(setter)] { setter(control.color()); });
}

template <typename Enum, std::size_t N, typename Setter>
static void add_choice(Container& parent, std::string label, Enum initial, const char* const (&names)[N], Setter setter) {
    std::vector<DropdownOption> options;
    for (std::size_t index = 0; index < N; ++index) {
        options.push_back({.label = names[index], .value = std::to_string(index)});
    }

    auto& control = parent.add<DropdownWidget>(
        WidgetValue<std::string>{std::to_string(static_cast<int>(initial))}, std::move(options), std::move(label),
        LabelPlacement::Inline
    );
    control.set_size({grow(), px(25)});
    control.trigger().style().padding({7.0f, 3.0f}).border_thickness(0.0f).border_radius(3.0f);
    control.on_select([&control, setter = std::move(setter)] { setter(static_cast<Enum>(std::stoi(control.value()))); });
}

template <typename Resolve>
static void add_style_fields(Container& parent, Resolve resolve) {
    const auto* current = resolve();
    if (current == nullptr) return;

    const auto& style = *current;
    const auto edit = [resolve]<typename T>(Style& (Style::*setter)(T)) {
        return [resolve, setter](T value) {
            if (Style* current = resolve()) (current->*setter)(std::move(value));
        };
    };

    const auto color = [&](const char* label, const ColorValue& value, Style& (Style::*setter)(Color)) {
        add_color(parent, label, value.value, edit(setter));
    };

    const auto number = [&](const char* label, float value, Style& (Style::*setter)(float), float maximum) {
        add_number(parent, label, value, edit(setter), 0.0f, maximum);
    };

    color("color", style.color(), &Style::color);
    color("background", style.background_color(), &Style::background_color);
    number("alpha", style.alpha(), &Style::alpha, 1.0f);
    add_number(parent, "background blur", style.blur(), edit.template operator()<int>(&Style::blur), 0, MAX_BLUR_STRENGTH);

    add_section(parent, "border", [resolve, edit](Container& body) {
        const auto* current = resolve();
        if (current == nullptr) return;

        static constexpr const char* types[] = {"solid", "dashed", "dotted", "none"};
        add_color(body, "color", current->border_color().value, edit.template operator()<Color>(&Style::border_color));
        add_choice(body, "type", current->border_style(), types, edit(&Style::border_style));
        add_number(
            body, "thickness", current->border_thickness(), edit.template operator()<float>(&Style::border_thickness), 0.0f,
            128.0f
        );
        add_number(body, "radius", current->border_radius(), edit.template operator()<float>(&Style::border_radius), 0.0f, 64.0f);
    });

    const auto shadow_fields = [&]<typename Shadow>(
                                   std::string label, const Shadow& (ComputedStyle::*get)() const, Style& (Style::*set)(Shadow)
                               ) {
        add_section(parent, std::move(label), [resolve, get, set](Container& section) {
            Style* current = resolve();
            if (current == nullptr) return;

            const Shadow value = (current->*get)();
            const auto change = [resolve, get, set](auto update) {
                return [resolve, get, set, update](auto... input) {
                    if (auto* style = resolve()) {
                        Shadow shadow = (style->*get)();
                        update(shadow, input...);
                        (style->*set)(std::move(shadow));
                    }
                };
            };
            add_color(section, "color", value.color, change([](Shadow& s, Color c) { s.color = std::move(c); }));
            add_point(section, "offset", value.offset, change([](Shadow& s, int axis, float offset) {
                          s.offset[axis] = offset;
                      }));
            add_number(section, "blur", value.blur, change([](Shadow& s, float blur) { s.blur = blur; }), 0.0f, 256.0f);
            if constexpr (std::same_as<Shadow, BoxShadow>) {
                add_number(
                    section, "spread", value.spread, change([](Shadow& s, float spread) { s.spread = spread; }), -128.0f, 256.0f
                );
            }
        });
    };

    shadow_fields("box shadow", &ComputedStyle::box_shadow, &Style::box_shadow);
    shadow_fields("drop shadow", &ComputedStyle::drop_shadow, &Style::drop_shadow);

    add_choice(parent, "box sizing", style.box_sizing(), sizing, edit.template operator()<BoxSizing>(&Style::box_sizing));
    add_choice(parent, "overflow", style.overflow(), overflow, edit.template operator()<Overflow>(&Style::overflow));
    add_section(parent, "padding", [resolve, edit](Container& group) {
        const auto* current = resolve();
        if (current == nullptr) return;

        const auto value = current->padding();
        add_number(group, "left", value.left, edit(&Style::padding_left), 0.0f, 128.0f);
        add_number(group, "top", value.top, edit(&Style::padding_top), 0.0f, 128.0f);
        add_number(group, "right", value.right, edit(&Style::padding_right), 0.0f, 128.0f);
        add_number(group, "bottom", value.bottom, edit(&Style::padding_bottom), 0.0f, 128.0f);
    });
    add_section(parent, "margin", [resolve, edit](Container& group) {
        const auto* current = resolve();
        if (current == nullptr) return;

        const auto value = current->margin();
        add_number(group, "left", value.left, edit(&Style::margin_left), 0.0f, 128.0f);
        add_number(group, "top", value.top, edit(&Style::margin_top), 0.0f, 128.0f);
        add_number(group, "right", value.right, edit(&Style::margin_right), 0.0f, 128.0f);
        add_number(group, "bottom", value.bottom, edit(&Style::margin_bottom), 0.0f, 128.0f);
    });
}

Inspector::Inspector(Surface& target)
    : Container("ui inspector", "Inspector"), m_target(target), m_panel(std::make_unique<inspectorPanel>()),
      m_pick_mode(inspectorPickMode::Idle) {
    set_size({grow(), grow()});
    set_spacing(6.0f);
    set_visible(false);

    m_panel->expanded.insert(m_target.root().identity());

    auto& toolbar = add_row(*this, "inspector-toolbar");
    auto& textures = m_target.runtime().textures();

    m_panel->inspect = &toolbar.add<inspectorIconButton>(textures.add("inspector-pick", INSPECT_SVG), "+");
    m_panel->inspect->set_id("inspector-pick");
    m_panel->inspect->set_tooltip("pick node");
    m_panel->inspect->on_click([this] {
        set_pick_mode(m_pick_mode == inspectorPickMode::Picking ? inspectorPickMode::Idle : inspectorPickMode::Picking);
    });

    auto& title = toolbar.add<TextWidget>("inspector");
    title.set_size({grow(), fit()});
    title.style().font_weight(FontWeight::Bold);

    auto& close = toolbar.add<inspectorIconButton>(textures.add("inspector-close", CLOSE_SVG), "×");
    close.set_id("inspector-close");
    close.set_tooltip("close inspector");
    close.on_click([this] { set_open(false); });

    auto& tree = add<VirtualLayout>("inspector-nodes", 24.0f);
    tree.set_size({grow(), percent(50)});
    tree.set_scrollable(true);
    tree.set_spacing(2.0f);
    tree.style().padding({3.0f, 3.0f}).scrollbar_size(8.0f);
    tree.set_items(0, [this](size_t index) -> Node& { return tree_row(index); });
    m_panel->tree = &tree;

    auto& tabs = add_row(*this, "inspector-tabs");
    tabs.style().background_color(inspector_tint(target.theme().accent_color, 0.12f)).border_radius(4.0f).padding({3.0f, 2.0f});
    const auto add_tab = [this, &tabs](const char* name, inspectorTab tab) {
        auto& button = tabs.add<inspectorAction>(name, LayoutSize{grow(), px(22)});
        m_panel->tabs[static_cast<size_t>(tab)] = &button;
        button.on_click([this, tab] {
            m_panel->tab = tab;
            m_panel->details_dirty = true;
        });
    };

    add_tab("properties", inspectorTab::Properties);
    add_tab("profiling", inspectorTab::Profiling);
    add_tab("highlight", inspectorTab::Highlight);

    m_panel->details = &add<Container>("inspector-sections");
    m_panel->details->set_size({grow(), grow()});
    m_panel->details->set_scrollable(true);
    m_panel->details->style().scrollbar_size(8.0f);
    m_panel->details->set_spacing(8.0f);
    m_panel->node_menu = &add<ContextMenuWidget>(ContextMenuItems{
        ContextMenuItem::action("remove", [this](ContextMenuWidget&) { remove_target(m_panel->menu_target); }),
    });
    m_panel->node_menu->set_id("inspector-node-menu");
    m_panel->node_menu->set_size({px(100), fit()});
}

Inspector::~Inspector() {
    if (m_target.profiler().enabled() && m_target.profiler().has_report()) m_target.profiler().save_report();
}

void Inspector::apply_theme_defaults(const Theme& theme) {
    Container::apply_theme_defaults(theme);
    style()
        .background_color(theme.background_secondary_color)
        .border_color(theme.controls.border_color)
        .border(BorderEdge{theme.controls.border_thickness, BorderType::Solid})
        .border_radius(0.0f)
        .padding({8.0f, 8.0f});
}

void Inspector::set_open(bool open) {
    if (open == is_open()) return;

    set_input_router(&m_panel_input);
    set_visible(open);
    auto& content = static_cast<ResizableContainer&>(m_target.root());
    content.set_resize(open ? ResizeAxes::X : ResizeAxes::None);

    if (!open) {
        content.set_size({grow(), grow()});
    }

    if (open) {
        m_panel->tree_refresh = 0.0f;
        return;
    }

    m_panel->node_menu->close();
    auto& profiler = m_target.profiler();
    profiler.set_enabled(false);
    profiler.save_report();
    m_panel->details_dirty = true;
    set_pick_mode(inspectorPickMode::Idle);
    m_panel_press = false;
    m_panel_hovered = false;
    m_target.input_router().set_inspector_pointer_blocked(false);
    m_target.clear_saved_popups();
}

void Inspector::set_hotkey(ImGuiKeyChord hotkey) {
    m_hotkey = hotkey;
}

void Inspector::begin_frame() {
    m_panel_input.begin_frame();
    if (ImGui::IsKeyChordPressed(m_hotkey)) set_open(!is_open());
}

bool Inspector::blocks_pointer_input() const {
    return m_pick_mode != inspectorPickMode::Idle;
}

bool Inspector::handles_content_resize(const UiEvent& event) const {
    const auto& content = static_cast<const ResizableContainer&>(m_target.root());
    return content.resizing() || (event.type == EventType::PointerDown && event.button == PointerButton::Left &&
                                  content.resize_handle_contains(event.position));
}

bool Inspector::handle_input(UiEvent& event) {
    if (!is_open()) return false;

    const auto mask = event_mask(event.type);
    const bool picking = m_pick_mode == inspectorPickMode::Picking;

    if (ui::contains(EventMask::Pointer, mask)) {
        if (handles_content_resize(event)) return false;

        if (m_pick_mode == inspectorPickMode::AwaitingRelease) {
            if (event.type == EventType::PointerUp && event.button == PointerButton::Left) {
                set_pick_mode(inspectorPickMode::Idle);
            }
            event.stop_propagation_and_block_native_input();
            return true;
        }

        const Rect panel = layout().visual_rect();
        m_panel_hovered = m_panel_press || (panel.valid() && panel.contains(event.position)) ||
                          m_panel_input.node_at(event.position, event.type) != nullptr;
        m_target.input_router().set_inspector_pointer_blocked(m_panel_hovered);
        if (m_panel_hovered) {
            m_pick_position.reset();
            if (event.type == EventType::PointerDown) {
                m_panel_press = true;
                m_target.preserve_app_popups();
            }
            if (event.type == EventType::PointerUp) m_panel_press = false;
            m_panel_input.dispatch(event);
            event.mark_handled();
            return true;
        }

        if (event.type == EventType::PointerDown) m_panel_input.set_focus(nullptr);

        if (picking) {
            m_pick_position = event.position;
            if (event.type == EventType::PointerDown && event.button == PointerButton::Left) {
                if (auto* node = pick_node(event.position)) {
                    select_node(node);
                    set_pick_mode(inspectorPickMode::AwaitingRelease);
                }
            }
            event.stop_propagation_and_block_native_input();
            return true;
        }
    }

    if (ui::contains(EventMask::Keyboard, mask) && (picking || m_panel_hovered || m_panel_input.focused_node() != nullptr)) {
        if (picking && event.is_cancel_or_escape()) set_pick_mode(inspectorPickMode::Idle);
        if (m_pick_mode != inspectorPickMode::Picking) m_panel_input.dispatch(event);
        event.mark_handled();
        return true;
    }
    return false;
}

void Inspector::set_pick_mode(inspectorPickMode mode) {
    if (m_pick_mode == mode) return;

    m_pick_mode = mode;
    m_pick_position.reset();

    const bool enabled = mode == inspectorPickMode::Picking;
    m_target.input_router().set_inspector_pick_mode(enabled);
    m_panel->inspect->set_tooltip(enabled ? "stop picking" : "pick node");
    m_panel->inspect->style().background_color(enabled ? m_target.theme().accent_color : m_target.theme().transparent);
}

Node* Inspector::selected_node() const {
    return m_selection == 0 ? nullptr : find_node(m_target.root(), m_selection);
}

void Inspector::select_node(Node* node) {
    m_selection = node == nullptr ? 0 : node->identity();
    m_panel->tab = inspectorTab::Properties;
    m_panel->tree_dirty = true;
    m_panel->details_dirty = true;
    for (auto* parent = node == nullptr ? nullptr : node->parent(); parent != nullptr; parent = parent->parent()) {
        m_panel->expanded.insert(parent->identity());
        if (parent == &m_target.root()) break;
    }
}

void Inspector::remove_target(uint64_t identity) {
    auto* node = find_node(m_target.root(), identity);
    if (node == nullptr || node == &m_target.root()) return;

    auto detached = node->parent()->detach(*node);
    if (detached == nullptr) return;

    m_panel->forget_subtree(*detached);
    m_panel->tree_dirty = true;
    m_panel->menu_target = 0;
    if (m_selection != 0 && selected_node() == nullptr) select_node(nullptr);

    // retain detached nodes for references held by the application
    detached->set_visible(false);
    detached->set_input_enabled(false);
    m_detached_nodes.push_back(std::move(detached));
}

static void update_profile_summary(TextWidget& labels, TextWidget& values, const Profiler& profiler, const Node* node) {
    if (!profiler.enabled()) {
        labels.set_text("");
        values.set_text("enable frame time to collect profiling data");
        return;
    }

    std::string label_text;
    std::string value_text;

    const auto add_metric = [&](std::string_view label, std::string value) {
        if (!label_text.empty()) {
            label_text += '\n';
            value_text += '\n';
        }
        label_text.append(label).append(":");
        value_text += value;
    };

    const auto add_time = [&](std::string_view label, double elapsed) { add_metric(label, std::format("{:.3f} ms", elapsed)); };
    const auto metrics = profiler.latest_metrics();
    const auto gpu = profiler.gpu_render_summary();

    add_time("frame", profiler.latest_frame_ms());
    add_time("update", metrics.update_ms);
    add_time("measure", metrics.measure_ms);
    add_time("layout", metrics.layout_ms);
    add_time("draw", metrics.draw_ms);
    add_time("input", metrics.input_ms);
    add_time("render call", metrics.render_ms);
    add_metric("nodes", std::to_string(metrics.nodes_drawn));
    add_metric("input work", std::format("{} entries / {} checks", metrics.input_entries, metrics.input_entry_checks));
    add_metric("dropped events", std::to_string(profiler.dropped_events()));

    if (gpu.samples > 0) {
        add_metric(
            "GPU",
            std::format(
                "{:.3f} ms avg / {:.3f}–{:.3f} ms ({} samples)", gpu.average_ms, gpu.minimum_ms, gpu.maximum_ms, gpu.samples
            )
        );
    }

    if (node != nullptr) {
        label_text += '\n';
        value_text += '\n';
        add_time("selected node", profiler.node_duration_ms(node->identity()));
        for (const auto& event : profiler.latest_events()) {
            if (event.node_identity == node->identity()) {
                add_time(event.name, static_cast<double>(event.end - event.start) / 1'000'000.0);
            }
        }
    }

    labels.set_text(std::move(label_text));
    values.set_text(std::move(value_text));
}

void Inspector::update_tree(float dt) {
    ++m_panel->tree_frame;

    // keep recently scrolled rows available for reuse
    std::erase_if(m_panel->visible_rows, [this](const auto& entry) {
        if (m_panel->tree_frame - entry.second.last_frame <= 8) return false;

        m_panel->tree->remove(*entry.second.node);
        return true;
    });

    m_panel->tree_refresh -= dt;
    auto& root = m_target.root();
    const bool refresh = m_panel->tree_refresh <= 0.0f;

    if (refresh) {
        m_panel->tree_refresh = 0.15f;
        std::erase_if(m_panel->expanded, [&](uint64_t id) { return find_node(root, id) == nullptr; });
        std::erase_if(m_panel->highlights, [&](const auto& entry) { return find_node(root, entry.first) == nullptr; });
    }

    if (!refresh && !m_panel->tree_dirty) {
        return;
    }

    std::vector<inspectorRow> rows;
    collect_rows(root, 0, m_panel->expanded, rows);

    m_panel->tree_dirty = false;
    if (rows == m_panel->rows) {
        return;
    }

    m_panel->rows = std::move(rows);
    m_panel->tree->set_items(m_panel->rows.size());
}

Node& Inspector::tree_row(size_t index) {
    const auto& row = m_panel->rows[index];
    const auto id = row.identity;
    const auto cached = m_panel->visible_rows.find(id);

    if (cached != m_panel->visible_rows.end()) {
        auto& entry = cached->second;
        const auto& model = entry.model;
        if (model.label == row.label && model.depth == row.depth && model.visible == row.visible) {
            entry.last_frame = m_panel->tree_frame;
            entry.node->set_header_state(row.expanded, id == m_selection, !row.has_children);
            return *entry.node;
        }
        m_panel->tree->remove(*entry.node);
        m_panel->visible_rows.erase(cached);
    }

    TreeHeader header{
        .depth = row.depth,
        .expanded = row.expanded,
        .selected = id == m_selection,
        .leaf = !row.has_children,
        .on_toggle =
            [this, id](bool open) {
                if (open)
                    m_panel->expanded.insert(id);
                else
                    m_panel->expanded.erase(id);
                m_panel->tree_dirty = true;
            },
        .on_select = [this, id] { select_node(id == m_selection ? nullptr : find_node(m_target.root(), id)); },
    };

    if (row.depth != 0) {
        header.on_context = [this, id](ImVec2 position) {
            m_panel->menu_target = id;
            m_panel->node_menu->open_at(position);
        };
    }

    auto& line = m_panel->tree->add<TreeContainer>(row.label, "inspector-node");
    line.set_header_only(std::move(header));
    if (!row.visible) {
        line.style().color(m_target.theme().text_secondary_color);
    }

    m_panel->visible_rows.emplace(id, inspectorVisibleRow{&line, m_panel->tree_frame, row});
    return line;
}

void Inspector::on_update(float dt) {
    const auto& theme = m_target.theme();

    auto* node = selected_node();
    if (node == nullptr && m_selection != 0) {
        select_node(nullptr);
    }

    update_tree(dt);

    if (m_panel->details_dirty) {
        m_panel->details_dirty = false;

        for (size_t index = 0; index < m_panel->tabs.size(); ++index) {
            auto& style = m_panel->tabs[index]->style();
            const bool active = index == static_cast<size_t>(m_panel->tab);
            style.color(active ? theme.text_color : theme.text_secondary_color)
                .font_weight(active ? FontWeight::Bold : FontWeight::Regular);
        }

        auto& details = *m_panel->details;
        details.clear();
        m_panel->profile_text = nullptr;

        switch (m_panel->tab) {
            case inspectorTab::Profiling: {
                add_checkbox(details, "collect frame data", m_target.profiler().enabled(), [this](bool enabled) {
                    auto& profiler = m_target.profiler();
                    profiler.set_enabled(enabled);
                    if (!enabled) profiler.save_report();
                    m_panel->profile_refresh = 0.0f;
                });

                auto& separator = details.add<Container>("inspector-profile-separator");
                separator.set_size({grow(), px(1)});
                separator.style().background_color(theme.border_color);

                auto& metrics = add_row(details, "inspector-profile-metrics");
                m_panel->profile_labels = &metrics.add<TextWidget>("");
                m_panel->profile_text = &metrics.add<TextWidget>("");
                m_panel->profile_refresh = 0.0f;
                break;
            }
            case inspectorTab::Highlight: {
                if (node == nullptr) {
                    details.add<TextWidget>("no node selected");
                    break;
                }

                const auto id = node->identity();
                const auto saved = m_panel->highlights.find(id);
                const auto options = saved == m_panel->highlights.end() ? highlightOptions{} : saved->second;
                const auto edit = [this, id](auto member) {
                    return [this, id, member](auto value) {
                        if (id == m_selection && selected_node() != nullptr) {
                            m_panel->highlights[id].*member = std::move(value);
                        }
                    };
                };

                add_checkbox(details, "rect", options.show_rect, edit(&highlightOptions::show_rect));
                add_checkbox(details, "padding", options.show_padding, edit(&highlightOptions::show_padding));
                add_checkbox(details, "show anchor", options.show_anchor, edit(&highlightOptions::show_anchor));
                add_color(details, "anchor color", options.anchor_color, edit(&highlightOptions::anchor_color));
                add_checkbox(details, "show origin", options.show_origin, edit(&highlightOptions::show_origin));
                add_color(details, "origin color", options.origin_color, edit(&highlightOptions::origin_color));
                add_number(details, "line thickness", options.marker_thickness, edit(&highlightOptions::marker_thickness), 1, 10);
                break;
            }
            case inspectorTab::Properties:
                if (node == nullptr) {
                    details.add<TextWidget>("no node selected");
                    break;
                }

                add_checkbox(details, "visible", node->visible(), [this](bool value) {
                    if (auto* selected = selected_node()) selected->set_visible(value);
                });

                add_checkbox(details, "input enabled", node->input_enabled(), [this](bool value) {
                    if (auto* selected = selected_node()) selected->set_input_enabled(value);
                });

                add_checkbox(details, "enabled", node->enabled(), [this](bool value) {
                    if (auto* selected = selected_node()) selected->set_enabled(value);
                });

                add_section(details, "layout", [this](Container& details) {
                    auto* node = selected_node();
                    if (node == nullptr) return;

                    static constexpr const char* modes[] = {"fixed", "percent", "fit", "grow"};
                    const auto edit_axis = [&](const char* label, LayoutAxis LayoutSize::* field, int axis_index) {
                        const auto initial = node->layout().size_spec().*field;
                        add_choice(
                            details, std::string(label) + " rule", initial.mode, modes,
                            [this, field, axis_index](LayoutSizeMode mode) {
                                if (auto* selected = selected_node()) {
                                    auto size = selected->layout().size_spec();
                                    auto& axis = size.*field;
                                    axis.mode = mode;
                                    switch (mode) {
                                        case LayoutSizeMode::Fixed:
                                            axis.value = selected->layout().size()[axis_index];
                                            break;
                                        case LayoutSizeMode::Percent:
                                            axis.value = 100.0f;
                                            break;
                                        case LayoutSizeMode::Grow:
                                            axis.value = 1.0f;
                                            break;
                                        case LayoutSizeMode::Fit:
                                            axis.value = 0.0f;
                                            break;
                                    }
                                    selected->set_size(size);
                                    m_panel->details_dirty = true;
                                }
                            }
                        );
                        if (initial.mode == LayoutSizeMode::Fit) return;

                        add_number(
                            details, label, initial.value,
                            [this, field](float value) {
                                if (auto* selected = selected_node()) {
                                    auto size = selected->layout().size_spec();
                                    (size.*field).value = value;
                                    selected->set_size(size);
                                }
                            },
                            0.0f, initial.mode == LayoutSizeMode::Percent ? 100.0f : 0.0f
                        );
                    };

                    add_checkbox(details, "in flow", node->layout().in_flow(), [this](bool value) {
                        if (auto* selected = selected_node()) {
                            auto config = selected->layout().config();
                            config.in_flow = value;
                            selected->set_layout(config);
                        }
                    });

                    edit_axis("width", &LayoutSize::width, 0);
                    edit_axis("height", &LayoutSize::height, 1);

                    add_section(details, "resolved bounds", [](Container& body) {
                        auto& metrics = add_row(body, "inspector-layout-metrics");
                        metrics.add<TextWidget>("measured size:\navailable size:\nscreen position:\nrendered size:");
                        metrics.add<TextWidget>("").set_id("inspector-layout-values");
                    });

                    add_section(details, "placement", [this](Container& body) {
                        auto* selected = selected_node();
                        if (selected == nullptr) return;

                        const auto edit_point = [&](const char* label, ImVec2 Placement::* member) {
                            add_point(
                                body, label, selected->layout().config().placement.*member,
                                [this, member](int axis, float value) {
                                    if (auto* node = selected_node()) {
                                        auto config = node->layout().config();
                                        (config.placement.*member)[axis] = value;
                                        config.in_flow = false;
                                        node->set_layout(config);
                                    }
                                }
                            );
                        };
                        edit_point("offset", &Placement::offset);
                        edit_point("anchor", &Placement::anchor);
                        edit_point("origin", &Placement::origin);
                    });
                });

                if (auto* styled = dynamic_cast<StyledNode*>(node)) {
                    add_section(details, "style", [this](Container& body) {
                        add_style_fields(body, [this]() -> Style* {
                            auto* selected = dynamic_cast<StyledNode*>(selected_node());
                            return selected == nullptr ? nullptr : &selected->style();
                        });
                    });

                    for (const bool before : {true, false}) {
                        const bool enabled = before ? styled->has_before() : styled->has_after();
                        add_checkbox(
                            details, before ? "before decoration" : "after decoration", enabled, [this, before](bool value) {
                                if (auto* selected = dynamic_cast<StyledNode*>(selected_node())) {
                                    if (before && value)
                                        selected->before();
                                    else if (before)
                                        selected->remove_before();
                                    else if (value)
                                        selected->after();
                                    else
                                        selected->remove_after();
                                    m_panel->details_dirty = true;
                                }
                            }
                        );
                        if (enabled) {
                            add_section(details, before ? "before style" : "after style", [this, before](Container& body) {
                                add_style_fields(body, [this, before]() -> Style* {
                                    auto* selected = dynamic_cast<StyledNode*>(selected_node());
                                    if (selected == nullptr || !(before ? selected->has_before() : selected->has_after()))
                                        return nullptr;
                                    return &(before ? selected->before() : selected->after()).style();
                                });
                            });
                        }
                    }
                }
                break;
        }
    }

    m_panel->profile_refresh -= dt;
    if (m_panel->profile_text != nullptr && m_panel->profile_refresh <= 0.0f) {
        m_panel->profile_refresh = 0.15f;
        update_profile_summary(*m_panel->profile_labels, *m_panel->profile_text, m_target.profiler(), node);
    }

    auto* layout_values = node == nullptr ? nullptr : m_panel->details->find("inspector-layout-values");
    if (layout_values != nullptr) {
        const auto& layout = node->layout();
        const ImVec2 measured = layout.measured_size();
        const ImVec2 available = layout.available_size();
        const Rect visual = layout.visual_rect();
        static_cast<TextWidget&>(*layout_values)
            .set_text(
                std::format(
                    "{:.1f} × {:.1f}\n{:.1f} × {:.1f}\n{:.1f}, {:.1f}\n{:.1f} × {:.1f}", measured.x, measured.y, available.x,
                    available.y, visual.min.x, visual.min.y, visual.size().x, visual.size().y
                )
            );
    }
}

static Rect inset_highlight_rect(Rect outer, BoxInsets insets) {
    const Rect inner = insets.inset_rect(outer);
    return {
        {std::clamp(inner.min.x, outer.min.x, outer.max.x), std::clamp(inner.min.y, outer.min.y, outer.max.y)},
        {std::clamp(inner.max.x, outer.min.x, outer.max.x), std::clamp(inner.max.y, outer.min.y, outer.max.y)},
    };
}

static void draw_node_highlight(const Painter& paint, const Node& node, const Theme& theme, const highlightOptions& options) {
    for (auto* ancestor = &node; ancestor != nullptr; ancestor = ancestor->parent()) {
        if (!is_node_visible(*ancestor)) return;
    }

    const auto& layout = node.layout();
    const Rect visual = layout.visual_rect();
    if (!visual.valid()) {
        return;
    }

    const Rect outer = paint.to_logical(visual);
    if (options.show_padding) {
        if (const auto* styled = dynamic_cast<const StyledNode*>(&node)) {
            const auto& style = styled->computed_style();
            const Rect padding = inset_highlight_rect(outer, style.border_widths());
            const Rect content = inset_highlight_rect(padding, style.padding());
            const auto color = rgba(0.30f, 0.80f, 0.44f, 0.32f);

            // fill the padding bands without tinting the content area
            paint.rect_filled({padding.min, {padding.max.x, content.min.y}}, color);
            paint.rect_filled({{padding.min.x, content.max.y}, padding.max}, color);
            paint.rect_filled({{padding.min.x, content.min.y}, {content.min.x, content.max.y}}, color);
            paint.rect_filled({{content.max.x, content.min.y}, {padding.max.x, content.max.y}}, color);
            paint.rect_outline(content, rgba(0.30f, 0.80f, 0.44f, 0.92f));
        }
    }

    if (options.show_rect) paint.rect_outline(outer, theme.accent_color, 2.0f);
    if (!options.show_anchor && !options.show_origin) return;

    const Rect local = layout.local_rect();
    const Rect arranged = layout.layout_rect();
    const Rect parent = layout.parent_content_rect();
    const Placement placement = layout.in_flow() ? Placement{} : layout.placement();
    const auto marker = [&](ImVec2 position, const Color& color) {
        const ImVec2 point =
            paint.to_logical(ImVec2{position.x + arranged.min.x - local.min.x, position.y + arranged.min.y - local.min.y});
        paint.line(point, paint.to_logical(ImVec2{visual.center().x, visual.min.y}), color, float(options.marker_thickness));
        paint.rect_filled({{point.x - 3.0f, point.y - 3.0f}, {point.x + 3.0f, point.y + 3.0f}}, color);
    };

    if (options.show_anchor) {
        marker(
            parent.valid()
                ? ImVec2{parent.min.x + parent.size().x * placement.anchor.x, parent.min.y + parent.size().y * placement.anchor.y}
                : local.min,
            options.anchor_color
        );
    }

    if (options.show_origin) {
        marker(
            {local.min.x + local.size().x * placement.origin.x, local.min.y + local.size().y * placement.origin.y},
            options.origin_color
        );
    }
}

void Inspector::draw_highlight() {
    const Painter paint(*ImGui::GetForegroundDrawList());
    const auto& theme = m_target.theme();
    for (const auto& [id, options] : m_panel->highlights) {
        if (!options.show_rect && !options.show_padding && !options.show_anchor && !options.show_origin) continue;
        if (const auto* node = find_node(m_target.root(), id)) draw_node_highlight(paint, *node, theme, options);
    }

    if (m_pick_position) {
        if (const auto* node = pick_node(*m_pick_position)) {
            draw_node_highlight(paint, *node, theme, {.show_rect = true});
        }
    }
}

void Inspector::draw_children() {
    m_target.raise_inspector();
    Container::draw_children();
    draw_highlight();
}
