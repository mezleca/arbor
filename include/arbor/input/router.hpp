#pragma once

#include "hit-test-index.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace ui {
    class Node;
    class Inspector;
    struct InputState;

    inline constexpr std::size_t POINTER_BUTTON_COUNT = 3;

    struct InputRouterStats {
        std::size_t entry_count = 0;
        std::size_t entry_checks = 0;
    };

    class InputRouter {
    public:
        InputRouter() = default;
        ~InputRouter();
        InputRouter(const InputRouter&) = delete;
        InputRouter& operator=(const InputRouter&) = delete;

        /// runs before node routing and persists across frames
        InputRouter& on_event(InputCallback callback);

        /// register hit regions again after each call
        void begin_frame();

        /// attaches node to this router and adds a screen-space target independently of its input mode.
        void register_target(Node& node, Rect rect, InputCallback callback = {}, EventMask events = EventMask::Pointer);

        /// consumes selected events in rect and prevents imgui from receiving them.
        void register_blocker(Rect rect, InputCallback callback = {}, EventMask events = EventMask::Pointer);

        /// attaches owner and consumes selected events outside its input descendants within rect.
        void register_blocker(Node& owner, Rect rect, InputCallback callback = {}, EventMask events = EventMask::Pointer);

        /// routes presses and moves to node until all buttons are released. releases reach hit descendants and bubble to node.
        /// transferring capture or intercepting its release sends Cancel to the previous owner.
        bool capture_pointer(Node& node);
        void release_pointer();

        /// cancels capture and clears presses pointing into a subtree. the captured node receives Cancel.
        void release_pointer(Node& subtree);

        /// changes keyboard focus, or clears it with nullptr. sends focus loss before focus gain.
        /// a non-null node must be visible, enabled and accept input. input mode does not restrict explicit focus.
        bool set_focus(Node* node);

        /// moves focus from a subtree to its nearest active blocker ancestor.
        void restore_focus(Node& subtree);

        Node* focused_node() {
            return m_focused_node;
        }

        const Node* focused_node() const {
            return m_focused_node;
        }

        const Node* captured_node() const {
            return m_pointer_capture;
        }

        /// invokes the router callback before node routing. stop_propagation skips node delivery.
        bool dispatch(UiEvent& event);

        /// bypasses hit testing and delivers to target and its parents, including hidden or disabled nodes.
        /// pending removal or stop_propagation ends delivery. focus notifications use this path after input is disabled.
        static bool dispatch_to(Node& target, UiEvent& event);

        /// returns the front target or blocking owner using the same hit rules as event dispatch.
        Node* node_at(ImVec2 position, EventType type = EventType::PointerMove) const;

        InputRouterStats stats() const;

    private:
        friend class Node;
        friend class Inspector;

        struct PressedPointer {
            std::vector<Node*> targets;

            // keep capture until the last release even when press delivery stops
            bool down = false;
            // carry native input blocking from the press to its matching release
            bool native_input_blocked = false;
        };

        void set_inspector_pick_mode(bool enabled);
        void set_inspector_pointer_blocked(bool blocked);

        void clear_input_state(Node& subtree);

        void detach(Node& subtree);

        void clear_inactive_targets();

        void cancel_capture();

        void refresh_pointer_state(ImVec2 position);
        static void set_input_target(Node*& current, Node* next, bool InputState::* flag);
        void set_hovered(const HitTestIndex::Route& route);

        bool dispatch_pointer(UiEvent& event);

        bool dispatch_release(UiEvent& event);

        bool dispatch_click(UiEvent& release, PressedPointer& pressed, const std::vector<Node*>& released);

        /// a nonempty eligible list restricts click delivery
        void route_pointer(UiEvent& event, std::vector<Node*>* reached = nullptr, const std::vector<Node*>& eligible = {});

        void dispatch_targets(
            UiEvent& event, const HitTestIndex::Route& route, std::vector<Node*>* reached, const std::vector<Node*>& eligible
        );

        bool dispatch_keyboard(UiEvent& event);

        static void dispatch_branch(Node& target, UiEvent& event, std::vector<Node*>& visited, Node* scope = nullptr);

        HitTestIndex m_hit_test;
        HitTestIndex::Route m_hover_route;
        InputCallback m_on_event;
        Node* m_focused_node = nullptr;
        bool m_inspector_pick_mode = false;
        bool m_inspector_pointer_blocked = false;
        Node* m_pointer_capture = nullptr;
        std::vector<Node*> m_hovered_nodes;
        Node* m_active_node = nullptr;
        std::array<PressedPointer, POINTER_BUTTON_COUNT> m_pressed{};
        std::vector<Node*> m_attached_nodes;
    };

} // namespace ui
