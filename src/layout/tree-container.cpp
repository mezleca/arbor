#include <arbor/layout/tree-container.hpp>
#include <arbor/style/theme.hpp>

#include <algorithm>
#include <imgui.h>

using namespace ui;

TreeContainer::TreeContainer(std::string label, std::string id)
    : Container(id.empty() ? label : std::move(id), "TreeContainer"), m_label(std::move(label)) {
    set_size({grow(), fit()});
}

TreeContainer& TreeContainer::set_header_only(TreeHeader header) {
    m_header = std::move(header);
    invalidate_measure();
    return *this;
}

void TreeContainer::set_header_state(bool expanded, bool selected, bool leaf) {
    if (m_header) {
        m_header->expanded = expanded;
        m_header->selected = selected;
        m_header->leaf = leaf;
    }
}

void TreeContainer::apply_theme_defaults(const Theme& theme) {
    Container::apply_theme_defaults(theme);
    style().color(theme.text_color);
}

ImVec2 TreeContainer::measure_content(ImVec2 available) const {
    ImGui::PushFont(font(), font_size());
    const float label_width =
        ImGui::CalcTextSize(m_label.c_str()).x + ImGui::GetFontSize() + box_insets().window_padding().x * 2.0f;
    const float header = ImGui::GetTextLineHeightWithSpacing();
    ImGui::PopFont();

    const float indent = ImGui::GetStyle().IndentSpacing;
    if (m_header) {
        return {label_width + indent * m_header->depth, header};
    }

    if (!m_open) return {label_width, header};

    ImVec2 size = measure_children({std::max(0.0F, available.x - indent), std::max(0.0F, available.y - header)});

    if (size.x > 0.0F) {
        size.x += indent;
    }

    size.x = std::max(size.x, label_width);
    size.y += header;
    return size;
}

bool TreeContainer::paint() {
    if (m_header) {
        auto& header = *m_header;
        const float indent = ImGui::GetStyle().IndentSpacing * header.depth;
        if (indent > 0.0f) ImGui::Indent(indent);

        ImGuiTreeNodeFlags flags =
            ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (header.leaf) flags |= ImGuiTreeNodeFlags_Leaf;
        if (header.selected) flags |= ImGuiTreeNodeFlags_Selected;
        ImGui::SetNextItemOpen(header.expanded, ImGuiCond_Always);
        const bool expanded = ImGui::TreeNodeEx(this, flags, "%s", m_label.c_str());
        const bool clicked = ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen();
        const bool context_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
        if (indent > 0.0f) ImGui::Unindent(indent);

        if (!header.leaf && expanded != header.expanded) {
            header.expanded = expanded;
            if (header.on_toggle) header.on_toggle(expanded);
        } else if (clicked && header.on_select) {
            header.on_select();
        } else if (context_clicked && header.on_context) {
            header.on_context(ImGui::GetIO().MousePos);
        }
        return false;
    }

    const bool open = ImGui::TreeNodeEx(this, ImGuiTreeNodeFlags_None, "%s", m_label.c_str());
    if (m_open != open) {
        m_open = open;
        invalidate_measure();
    }

    if (!open) {
        set_layout_rect({ImGui::GetItemRectMin(), ImGui::GetItemRectMax()});
        return false;
    }

    // give the body only the space below the header
    const ImVec2 body_position = ImGui::GetCursorScreenPos();
    m_outer_rect = layout().visual_rect();
    m_body_size = {
        std::max(0.0F, m_outer_rect.max.x - body_position.x),
        std::max(0.0F, m_outer_rect.max.y - body_position.y),
    };
    return Container::paint();
}

void TreeContainer::on_draw_end() {
    Container::on_draw_end();
    const Rect body_rect = layout().visual_rect();
    m_outer_rect.max.x = std::max(m_outer_rect.max.x, body_rect.max.x);
    m_outer_rect.max.y = std::max(m_outer_rect.max.y, body_rect.max.y);
    set_layout_rect(m_outer_rect);
    ImGui::TreePop();
}

ImVec2 TreeContainer::child_window_size() const {
    return m_body_size;
}

Rect TreeContainer::shadow_rect(Rect) const {
    return m_outer_rect;
}
