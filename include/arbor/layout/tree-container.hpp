#pragma once

#include "container.hpp"

#include <functional>
#include <optional>
#include <string>

namespace ui {
    struct TreeHeader {
        int depth = 0;
        bool expanded = false;
        bool selected = false;
        bool leaf = false;
        std::function<void(bool)> on_toggle;
        std::function<void()> on_select;
        std::function<void(ImVec2)> on_context;
    };

    class TreeContainer final : public Container {
    public:
        explicit TreeContainer(std::string label, std::string id = {});
        TreeContainer& set_header_only(TreeHeader header);
        void set_header_state(bool expanded, bool selected, bool leaf);
        bool is_open() const {
            return m_open;
        }

    private:
        void apply_theme_defaults(const Theme& theme) override;
        ImVec2 measure_content(ImVec2 available) const override;
        bool paint() override;
        void on_draw_end() override;
        ImVec2 child_window_size() const override;
        Rect shadow_rect(Rect child_rect) const override;

        std::string m_label;
        std::optional<TreeHeader> m_header;
        bool m_open = false;
        Rect m_outer_rect{};
        ImVec2 m_body_size;
    };
} // namespace ui
