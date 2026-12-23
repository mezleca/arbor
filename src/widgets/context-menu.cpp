#include <arbor/widgets/context-menu.hpp>

#include <arbor/style/theme.hpp>
#include <arbor/style/motion.hpp>
#include <arbor/surface.hpp>
#include <arbor/imgui/painter.hpp>
#include <arbor/resources/texture-registry.hpp>
#include <arbor/runtime.hpp>

#include <algorithm>
#include <utility>

using namespace ui;

ContextMenuStyle ContextMenuStyle::from_theme(const Theme& theme) {
    return {
        .hover_background = theme.controls.hover_color,
        .pressed_background = theme.controls.active_color,
        .hover_text = theme.accent_hover_color,
    };
}

class ui::ContextMenuItemNode final : public Widget {
public:
    ContextMenuItemNode(ContextMenuWidget& menu, ContextMenuItem item, bool custom_content)
        : Widget("item", "ContextMenuItem"), m_menu(menu), m_label(std::move(item.label)), m_callback(std::move(item.callback)),
          m_close_on_activate(item.close_on_activate), m_custom_content(custom_content) {}

    bool accepts_input() const override {
        return m_menu.is_open() && Widget::accepts_input();
    }

protected:
    void apply_theme_defaults(const Theme& theme) override {
        m_base_text = theme.text_color;
        style()
            .color(theme.text_color)
            .background_color(theme.transparent)
            .padding(BoxInsets{theme.metrics.item_inner_spacing.x, theme.metrics.item_inner_spacing.y})
            .border(BorderEdge{0.0F, BorderType::None})
            .border_radius(theme.controls.rounding)
            .cursor(ImGuiMouseCursor_Hand);

        set_size({grow(), px(theme.controls.font_size + (theme.metrics.item_inner_spacing.y * 2.0F))});
    }

private:
    friend class ContextMenuWidget;

    std::pair<Color, Color> row_colors(const ComputedStyle& base, const ContextMenuWidget& root) const {
        const auto& background = base.background_color().value;
        const auto& text = m_custom_content ? m_base_text : base.color().value;
        if (!enabled()) return {background, text};

        const auto input = subtree_input_state();
        const auto& colors = root.m_widget_style.get();
        if (root.m_text_only_hover) {
            if (input.hovered) return {background, colors.hover_text.value_or(text)};
        } else if (input.active) {
            return {colors.pressed_background.value_or(background), text};
        } else if (input.hovered) {
            return {colors.hover_background.value_or(background), text};
        }
        return {background, text};
    }

    void on_update(float dt) override {
        const auto& root = m_menu.root_menu();
        const auto [background, text] = row_colors(computed_style(), root);
        const auto transition = root.m_widget_style.get().transition;
        m_background.update(background, transition, dt);
        m_text.update(text, transition, dt);
        if (m_custom_content) style().color(m_text.sample(text, transition));
    }

    void mouse_move_event(UiEvent&) override {
        if (m_submenu != nullptr) {
            m_menu.open_submenu(*this);
        }
    }

    void click_event(UiEvent& event) override {
        if (event.button != PointerButton::Left) {
            return;
        }

        m_menu.activate_item(*this);
        event.stop_propagation();
    }

    void paint_surface(const PaintContext& context) const override {
        const auto& root = m_menu.root_menu();
        const auto background = row_colors(context.style, root).first;
        const Color current = m_background.sample(background, root.m_widget_style.get().transition);
        context.painter.frame_surface(context.rect, context.style, current);
    }

    void paint_content(const PaintContext& context) override {
        const Rect content = context.content_rect;
        if (!m_custom_content) {
            const auto& root = m_menu.root_menu();
            const auto text = row_colors(context.style, root).second;
            const Color tint = m_text.sample(text, root.m_widget_style.get().transition);
            const ImVec2 text_size = context.painter.text_size(m_label);
            Rect text_rect = content;
            if (m_submenu != nullptr) {
                text_rect.max.x = std::max(text_rect.min.x, text_rect.max.x - 22.0f);
            }
            context.painter.push_clip(text_rect);
            context.painter.text({content.min.x, content.min.y + ((content.size().y - text_size.y) * 0.5f)}, tint, m_label);
            context.painter.pop_clip();
        }

        if (m_submenu != nullptr) {
            draw_submenu_icon(context);
        }
    }

    void draw_submenu_icon(const PaintContext& context) const {
        const auto& tint = m_custom_content ? m_base_text : context.style.color().value;
        const Rect content = context.content_rect;
        const float icon_size = std::min(13.0f, std::min(content.size().x, content.size().y));
        const Rect icon = Rect::from_position_size(
            {content.max.x - icon_size, content.min.y + ((content.size().y - icon_size) * 0.5F)}, {icon_size, icon_size}
        );

        if (m_menu.m_submenu_icon == nullptr) {
            context.painter.triangle(
                {icon.min.x + (icon_size * 0.5F), icon.min.y + (icon_size * 0.5F)}, {icon_size * 0.5F, icon_size * 0.3F}, tint,
                TriangleDirection::Right
            );
            return;
        }

        const Rect native_icon = context.painter.to_screen(icon);
        const ImTextureID texture = m_menu.m_submenu_icon->get(native_icon.size());
        context.painter.draw_list().AddImageQuad(
            texture, native_icon.min, {native_icon.max.x, native_icon.min.y}, native_icon.max,
            {native_icon.min.x, native_icon.max.y}, {0, 1}, {0, 0}, {1, 0}, {1, 1}, ImGui::GetColorU32(tint.rgba())
        );
    }

    ContextMenuWidget& m_menu;
    std::string m_label;
    ContextMenuCallback m_callback;
    Color m_base_text;
    StyleMotion<Color> m_background;
    StyleMotion<Color> m_text;
    ContextMenuWidget* m_submenu = nullptr;
    bool m_close_on_activate = true;
    bool m_custom_content = false;
};

ContextMenuWidget::ContextMenuWidget(ContextMenuItems items, Texture* submenu_icon)
    : Widget({}, "ContextMenu"), m_submenu_icon(submenu_icon) {
    set_layout({.in_flow = false});
    set_size({px(184.0F), fit()});
    set_visible(false);
    set_input_enabled(false);

    set_items(std::move(items));
}

void ContextMenuWidget::mouse_move_event(UiEvent& event) {
    root_menu().update_pointer_hover(event.position);
}

ContextMenuWidget::ContextMenuWidget(ContextMenuItems items, TextureHandle submenu_icon)
    : ContextMenuWidget(std::move(items), submenu_icon.get()) {
    set_submenu_icon(std::move(submenu_icon));
}

void ContextMenuWidget::apply_theme_defaults(const Theme& theme) {
    Container::apply_theme_defaults(theme);
    m_widget_style.set_default(ContextMenuStyle::from_theme(theme));
    set_spacing(0.0F);
    if (m_submenu_icon == nullptr) {
        set_submenu_icon(surface().runtime().textures().find("context-menu-chevron"));
    }
    style()
        .font_size(theme.controls.font_size)
        .padding({4.0f, 4.0f})
        .background_color(theme.background_secondary_color)
        .border(BorderEdge{theme.controls.border_thickness, BorderType::Solid})
        .border_radius(theme.metrics.popup_rounding)
        .border_color(theme.border_color);
}

ContextMenuWidget& ContextMenuWidget::set_items(ContextMenuItems items) {
    m_items.clear();
    clear();

    for (ContextMenuItem& item : items) {
        auto children = std::move(item.children);
        auto build_content = std::move(item.build_content);
        auto& menu_item = add<ContextMenuItemNode>(*this, std::move(item), bool(build_content));
        m_items.push_back(&menu_item);
        if (build_content) {
            build_content(menu_item);
        }

        if (children.empty()) {
            continue;
        }

        auto& submenu = add<ContextMenuWidget>(std::move(children), m_submenu_icon);
        if (m_submenu_icon_handle) {
            submenu.set_submenu_icon(m_submenu_icon_handle);
        }
        submenu.m_parent_menu = this;
        submenu.set_hover_close_delay(m_hover_close_delay_duration);
        menu_item.m_submenu = &submenu;
    }

    return *this;
}

ContextMenuWidget& ContextMenuWidget::set_text_only_hover(bool enabled) {
    root_menu().m_text_only_hover = enabled;
    return *this;
}

ContextMenuWidget& ContextMenuWidget::set_widget_style(std::optional<ContextMenuStyle> style) {
    root_menu().m_widget_style.set_override(std::move(style));
    return *this;
}

const ContextMenuStyle& ContextMenuWidget::widget_style() const {
    return root_menu().m_widget_style.get();
}

ContextMenuWidget& ContextMenuWidget::set_submenu_icon(Texture* icon) {
    if (m_submenu_icon == icon) {
        return *this;
    }

    m_submenu_icon = icon;
    m_submenu_icon_handle.reset();

    for (ContextMenuItemNode* item : m_items) {
        if (item->m_submenu != nullptr) {
            item->m_submenu->set_submenu_icon(icon);
        }
    }

    return *this;
}

ContextMenuWidget& ContextMenuWidget::set_submenu_icon(TextureHandle icon) {
    m_submenu_icon = icon.get();
    m_submenu_icon_handle = std::move(icon);
    for (ContextMenuItemNode* item : m_items) {
        if (item->m_submenu != nullptr) {
            item->m_submenu->set_submenu_icon(m_submenu_icon_handle);
        }
    }
    return *this;
}

ContextMenuWidget& ContextMenuWidget::set_hover_close_delay(float seconds) {
    m_hover_close_delay_duration = std::max(0.0F, seconds);

    for (ContextMenuItemNode* item : m_items) {
        if (item->m_submenu != nullptr) {
            item->m_submenu->set_hover_close_delay(m_hover_close_delay_duration);
        }
    }

    return *this;
}

void ContextMenuWidget::open() {
    if (m_parent_menu != nullptr) {
        activate();
        return;
    }

    if (ImGui::GetCurrentContext() != nullptr) {
        open_at(ImGui::GetIO().MousePos);
    }
}

void ContextMenuWidget::open_at(ImVec2 screen_position) {
    if (m_parent_menu != nullptr) {
        activate();
        return;
    }

    const Rect work_area = viewport_work_area();
    if (!work_area.valid()) {
        return;
    }
    LayoutConfig config = layout().config();

    // placement offsets are logical, pointer and viewport coordinates are already scaled
    const float scale = dpi_scale();
    config.placement.offset = {(screen_position.x - work_area.min.x) / scale, (screen_position.y - work_area.min.y) / scale};
    set_layout(config);
    invalidate_measure();
    activate();
}

void ContextMenuWidget::activate() {
    if (m_open) {
        return;
    }

    m_closing = false;
    m_open = true;
    m_outside_time = 0.0f;
    if (m_parent_menu == nullptr) {
        m_pointer_was_inside = false;
    }
    set_visible(true);
    set_input_enabled(true);
    fade_in();
}

void ContextMenuWidget::close() {
    if (!m_open) {
        return;
    }

    m_open = false;
    m_closing = true;
    fade_out();
    for (ContextMenuItemNode* item : m_items) {
        if (item->m_submenu != nullptr) {
            item->m_submenu->close();
        }
    }
}

void ContextMenuWidget::cancel_close() {
    ContextMenuWidget& root = root_menu();
    if (root.m_closing) {
        root.activate();
    }
}

void ContextMenuWidget::on_update(float dt) {
    if (m_parent_menu == nullptr && m_open && ImGui::GetCurrentContext() != nullptr) {
        update_pointer_hover(ImGui::GetIO().MousePos, std::max(0.0f, dt));
    }

    if (m_closing && opacity() <= VISIBILITY_OPACITY_THRESHOLD) {
        m_closing = false;
        set_visible(false);
        set_input_enabled(false);
        set_opacity(0.0F);
    }
}

void ContextMenuWidget::on_measure() {
    Container::on_measure();
    if (m_parent_menu != nullptr || !m_open) return;

    const Rect work_area = viewport_work_area();
    if (!work_area.valid()) return;

    LayoutConfig config = layout().config();
    const float scale = dpi_scale();
    const ImVec2 position = clamp_position(
        work_area, layout().intrinsic_size(),
        {work_area.min.x + config.placement.offset.x * scale, work_area.min.y + config.placement.offset.y * scale}
    );
    config.placement.offset = {(position.x - work_area.min.x) / scale, (position.y - work_area.min.y) / scale};
    set_layout(config);
}

bool ContextMenuWidget::paint() {
    if (m_parent_menu == nullptr) {
        const Rect work_area = viewport_work_area();
        if (work_area.valid()) {
            const ImVec2 offset = layout().placement().offset;
            const float scale = dpi_scale();
            ImGui::SetCursorScreenPos({work_area.min.x + offset.x * scale, work_area.min.y + offset.y * scale});
        }
    }
    return Container::paint();
}

void ContextMenuWidget::draw_children() {
    arrange_children(child_layout_size());
    for (ContextMenuItemNode* item : m_items) {
        if (!item->removal_pending()) {
            item->draw();
        }
    }
}

void ContextMenuWidget::on_draw_end() {
    Container::on_draw_end();

    // draw open submenus after their parent items so their hit regions sit above the parent menu.
    for (ContextMenuItemNode* item : m_items) {
        if (item->m_submenu == nullptr || !item->m_submenu->is_open()) {
            continue;
        }

        position_submenu(*item->m_submenu, *item);
    }

    if (m_parent_menu != nullptr || ImGui::GetCurrentContext() == nullptr) {
        return;
    }

    const Rect work_area = viewport_work_area();
    if (!work_area.valid()) {
        return;
    }

    // block outside clicks without intercepting the menu items
    owning_input_router().register_blocker(*this, work_area, [this](UiEvent& event) {
        if (event.type == EventType::PointerMove) {
            update_pointer_hover(event.position);
            return;
        }

        if (event.type == EventType::PointerDown) {
            close();
        }
    });
}

void ContextMenuWidget::activate_item(ContextMenuItemNode& item) {
    if (item.m_submenu != nullptr) {
        open_submenu(item);
        return;
    }

    ContextMenuWidget& root = root_menu();
    if (item.m_close_on_activate) {
        root.close();
    }
    if (item.m_callback) {
        item.m_callback(root);
    }
}

void ContextMenuWidget::open_submenu(ContextMenuItemNode& item) {
    for (ContextMenuItemNode* sibling : m_items) {
        if (sibling != &item && sibling->m_submenu != nullptr) {
            sibling->m_submenu->close();
        }
    }

    item.m_submenu->activate();
}

void ContextMenuWidget::update_pointer_hover(ImVec2 position, float dt) {
    if (contains_open_menu(position)) {
        m_pointer_was_inside = true;
        m_outside_time = 0.0f;
        update_submenu_hover(position, dt);
        return;
    }

    if (!m_pointer_was_inside) return;

    m_outside_time += dt;
    if (m_outside_time >= m_hover_close_delay_duration) close();
}

void ContextMenuWidget::update_submenu_hover(ImVec2 position, float dt) {
    for (ContextMenuItemNode* item : m_items) {
        ContextMenuWidget* submenu = item->m_submenu;
        if (submenu == nullptr || !submenu->is_open()) {
            continue;
        }

        const Rect item_rect = item->layout().visual_rect();
        const Rect submenu_rect = submenu->layout().visual_rect();
        const Rect submenu_gap = {
            {std::min(item_rect.max.x, submenu_rect.max.x), std::max(item_rect.min.y, submenu_rect.min.y)},
            {std::max(item_rect.min.x, submenu_rect.min.x), std::min(item_rect.max.y, submenu_rect.max.y)},
        };

        // keep the submenu open while the pointer crosses the space between the item and its submenu.
        if (item_rect.contains(position) || submenu_gap.contains(position) || submenu->contains_open_menu(position)) {
            submenu->m_outside_time = 0.0f;
            submenu->update_submenu_hover(position, dt);
        } else {
            submenu->m_outside_time += dt;
            if (submenu->m_outside_time >= submenu->m_hover_close_delay_duration) submenu->close();
        }
    }
}

void ContextMenuWidget::position_submenu(ContextMenuWidget& submenu, const ContextMenuItemNode& item) {
    const Rect item_rect = item.layout().visual_rect();
    const Rect work_area = viewport_work_area();
    const ImVec2 submenu_size = submenu.layout().intrinsic_size();

    const float scale = dpi_scale();
    const float submenu_gap = 6.0f * scale;
    float screen_x = item_rect.max.x + submenu_gap;
    if (screen_x + submenu_size.x > work_area.max.x) {
        screen_x = item_rect.min.x - submenu_size.x - submenu_gap;
    }

    const ImVec2 position = clamp_position(work_area, submenu_size, {screen_x, item_rect.min.y});
    const ImVec2 window_position = ImGui::GetWindowPos();
    const ImVec2 content_offset = ImGui::GetCursorStartPos();
    const ImVec2 content_origin = {window_position.x + content_offset.x, window_position.y + content_offset.y};
    LayoutConfig config = submenu.layout().config();
    config.placement.offset = {(position.x - content_origin.x) / scale, (position.y - content_origin.y) / scale};
    submenu.set_layout(config);
    submenu.draw();
}

bool ContextMenuWidget::contains_open_menu(ImVec2 position) const {
    if (layout().visual_rect().contains(position)) {
        return true;
    }

    for (const ContextMenuItemNode* item : m_items) {
        if (item->m_submenu != nullptr && item->m_submenu->is_open() && item->m_submenu->contains_open_menu(position)) {
            return true;
        }
    }

    return false;
}

ContextMenuWidget& ContextMenuWidget::root_menu() {
    return const_cast<ContextMenuWidget&>(std::as_const(*this).root_menu());
}

const ContextMenuWidget& ContextMenuWidget::root_menu() const {
    const ContextMenuWidget* root = this;
    while (root->m_parent_menu != nullptr)
        root = root->m_parent_menu;
    return *root;
}
