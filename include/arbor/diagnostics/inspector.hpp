#pragma once

#include "../input/router.hpp"
#include "../layout/container.hpp"

#include <optional>

namespace ui {
    class Surface;
    class inspectorPanel;

    enum class inspectorPickMode : uint8_t;

    class Inspector final : public Container {
    public:
        explicit Inspector(Surface& target);
        ~Inspector();

        void set_open(bool open);
        bool is_open() const {
            return visible();
        }

        void set_hotkey(ImGuiKeyChord hotkey);

    private:
        friend class Surface;

        bool blocks_pointer_input() const;
        bool handle_input(UiEvent& event);
        void begin_frame();
        void apply_theme_defaults(const Theme& theme) override;
        void on_update(float dt) override;
        void update_tree(float dt);
        Node& tree_row(size_t index);
        void draw_children() override;
        bool handles_content_resize(const UiEvent& event) const;
        void set_pick_mode(inspectorPickMode mode);
        void select_node(Node* node);
        Node* selected_node() const;
        Node* pick_node(ImVec2 position) const;
        void remove_target(uint64_t identity);
        void draw_highlight();

        Surface& m_target;
        InputRouter m_panel_input;
        std::unique_ptr<inspectorPanel> m_panel;
        std::vector<std::unique_ptr<Node>> m_detached_nodes;
        ImGuiKeyChord m_hotkey = ImGuiMod_Shift | ImGuiKey_D;
        uint64_t m_selection = 0;
        std::optional<ImVec2> m_pick_position;
        inspectorPickMode m_pick_mode;
        bool m_panel_press = false;
        bool m_panel_hovered = false;
    };
} // namespace ui
