#pragma once

#include "backends/backend.hpp"
#include "file-dialog/file-dialog.hpp"
#include "style/theme.hpp"
#include "imgui/effects/effects.hpp"
#include "imgui/paint-state.hpp"
#include "input/router.hpp"

#include <imgui.h>
#include <memory>
#include <string_view>
#include <vector>

struct ImGuiPopupData;

namespace ui {
    class Inspector;
    class Node;
    class Profiler;
    class Runtime;
    class Font;
    class LayerContainer;
    class RaylibBackend;

    struct SurfaceConfig {
        // required even when the remaining configuration uses defaults
        std::unique_ptr<Backend> backend;
        bool enable_inspector = false;
        std::unique_ptr<FileDialogBackend> file_dialog_backend;
    };

    class Surface {
    public:
        explicit Surface(Runtime& runtime, SurfaceConfig config = {});
        ~Surface();

        Surface(const Surface&) = delete;
        Surface& operator=(const Surface&) = delete;

        void exit() {
            m_done = true;
        }

        void process_events();

        /// call after process_events and pair with end_frame
        void begin_frame();

        void end_frame();

        void frame();

        void update(float dt);

        void draw();

        /// returns true when the event was handled or blocked
        bool dispatch(UiEvent& event);

        bool is_done() const {
            return m_done;
        }

        /// applies the multiplier to the backend's content scale on the next frame
        void set_scale(float scale);

        float scale() const {
            return m_scale;
        }

        /// falls back to the current ImGui font if the id cannot be resolved
        ImFont* get_font(std::string_view id) const;

        void set_primary_font(Font* font);

        /// falls back to the current ImGui font if the primary font cannot be resolved
        ImFont* get_primary_font() const;

        InputRouter& input_router() {
            return m_input_router;
        }

        FileDialogBackend& file_dialog() {
            return *m_file_dialog;
        }

        Profiler& profiler() {
            return *m_profiler;
        }

        const Profiler& profiler() const {
            return *m_profiler;
        }

        Inspector* inspector() {
            return m_inspector;
        }

        const Inspector* inspector() const {
            return m_inspector;
        }

        EffectRegistry& effects() {
            return m_effects;
        }

        const EffectRegistry& effects() const {
            return m_effects;
        }

        PaintState& paint_state() {
            return m_paint_state;
        }

        const Theme& theme() const {
            return m_theme;
        }

        /// reapplies theme defaults across the retained tree
        void set_theme(Theme theme);

        Runtime& runtime() {
            return m_runtime;
        }

        Node& root() {
            return *m_content_root;
        }

        Backend& backend() {
            return *m_backend;
        }

        ImGuiContext* imgui_context() {
            return m_context;
        }

    private:
        friend class Inspector;
        friend class RaylibBackend;

        bool inspector_blocks_pointer_input() const;
        static ImFont* resolve_font(Font* font);
        void initialize(bool enable_inspector);
        void configure_style(float scale);
        void apply_theme_colors();
        void raise_inspector();
        void preserve_app_popups();
        void restore_app_popups() const;
        void clear_saved_popups();
        static std::unique_ptr<FileDialogBackend> make_file_dialog_backend();

        Runtime& m_runtime;
        Theme m_theme;
        ImGuiContext* m_context = nullptr;
        ImGuiContext* m_previous_context = nullptr;
        std::unique_ptr<Backend> m_backend;
        std::unique_ptr<FileDialogBackend> m_file_dialog;
        std::unique_ptr<LayerContainer> m_root;
        Node* m_content_root = nullptr;
        InputRouter m_input_router;
        EffectRegistry m_effects;
        PaintState m_paint_state;
        std::unique_ptr<Profiler> m_profiler;
        Inspector* m_inspector = nullptr;
        ImGuiID m_inspector_window = 0;
        std::vector<ImGuiPopupData> m_saved_popups;
        Font* m_primary_font = nullptr;
        float m_scale = 1.0f;
        float m_content_scale = 1.0f;
        bool m_done = false;
    };
} // namespace ui
