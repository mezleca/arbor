#include <arbor/surface.hpp>

#include <arbor/diagnostics/profiler.hpp>
#include <arbor/imgui/context-scope.hpp>
#include <arbor/diagnostics/inspector.hpp>
#include <arbor/layout/layer-container.hpp>
#include <arbor/layout/resizable-container.hpp>
#include <arbor/runtime.hpp>
#include <arbor/style/theme.hpp>

#include <algorithm>
#include <cmath>
#include <imgui_internal.h>
#include <stdexcept>
#include <utility>

using namespace ui;

static void invalidate_measurements(Node& node) {
    node.invalidate_measure();
    for (const auto& child : node.children()) {
        invalidate_measurements(*child);
    }
}

static bool is_inspector_popup(const ImGuiWindow* window, ImGuiID inspector_window) {
    for (auto* parent = window; parent != nullptr; parent = parent->ParentWindow) {
        if (parent->ID == inspector_window) return true;
    }
    return false;
}

class SurfaceContent final : public ResizableContainer {
public:
    SurfaceContent() : ResizableContainer("content") {
        set_type_name("SurfaceContent");
        set_size({grow(), grow()});
    }

    void apply_theme_defaults(const Theme& theme) override {
        ResizableContainer::apply_theme_defaults(theme);
        style()
            .background_color(theme.background_color)
            .border_color(theme.controls.border_color)
            .border(BorderEdge{0.0F, BorderType::None});
    }
};

Surface::Surface(Runtime& runtime, SurfaceConfig config)
    : m_runtime(runtime), m_theme(runtime.theme()), m_backend(std::move(config.backend)),
      m_file_dialog(config.file_dialog_backend != nullptr ? std::move(config.file_dialog_backend) : make_file_dialog_backend()),
      m_profiler(std::make_unique<Profiler>(runtime.performance_directory())) {
    initialize(config.enable_inspector);
}

Surface::~Surface() {
    ImGuiContext* previous_context = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(m_context);

    m_root.reset();
    m_content_root = nullptr;
    m_inspector = nullptr;

    m_effects.shutdown();
    m_runtime.fonts().release_context(m_context);
    m_runtime.textures().release_context(m_context);
    m_backend->shutdown_imgui();
    ImGui::DestroyContext(m_context);
    ImGui::SetCurrentContext(previous_context == m_context ? nullptr : previous_context);
    m_context = nullptr;
}

void Surface::process_events() {
    m_backend->process_events(*this);
}

void Surface::set_scale(float scale) {
    if (!std::isfinite(scale) || scale <= 0.0f) {
        throw std::invalid_argument("surface scale must be finite and positive");
    }

    m_scale = scale;
}

void Surface::set_theme(Theme theme) {
    m_theme = std::move(theme);

    const ImGuiContextScope scope(m_context);

    configure_style(m_content_scale);
    m_root->apply_theme(m_theme);
}

ImFont* Surface::resolve_font(Font* font) {
    ImFont* resolved = font != nullptr ? font->get() : nullptr;
    return resolved != nullptr ? resolved : ImGui::GetFont();
}

ImFont* Surface::get_font(std::string_view id) const {
    const ImGuiContextScope scope(m_context);
    return resolve_font(m_runtime.fonts().find(id));
}

ImFont* Surface::get_primary_font() const {
    const ImGuiContextScope scope(m_context);
    return resolve_font(m_primary_font);
}

void Surface::set_primary_font(Font* font) {
    const ImGuiContextScope scope(m_context);
    m_primary_font = font;
    m_root->style().font(font);
    ImFont* resolved = font != nullptr ? font->get() : nullptr;
    ImGui::GetIO().FontDefault = resolved;
}

void Surface::initialize(bool enable_inspector) {
    if (m_backend == nullptr) {
        throw std::runtime_error("m_backend is nullptr");
    }

    if (!m_backend->initialize()) {
        throw std::runtime_error("failed to initialize backend");
    }

    m_context = ImGui::CreateContext();
    const ImGuiContextScope scope(m_context);

    ImGuiIO& io = ImGui::GetIO();
    // reserve cursor updates for the surface after drawing
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.Fonts->Flags |= ImFontAtlasFlags_NoBakedRoundCorners;
    io.Fonts->AddFontDefaultVector();

    configure_style(m_backend->content_scale());
    m_backend->register_effects(m_effects);

    if (!m_backend->initialize_imgui()) {
        throw std::runtime_error("failed to initialize imgui");
    }

    if (!m_effects.initialize()) {
        throw std::runtime_error("failed to initialize effects");
    }

    // attach the router and profiler before adding descendants
    m_root = std::make_unique<LayerContainer>("ui-surface", LayerMode::Window);
    m_root->set_direction(StackDirection::Horizontal);
    Node& root = *m_root;
    root.set_surface(this);
    root.set_input_router(&m_input_router);
    root.set_profiler(m_profiler.get());

    auto& content = m_root->add<SurfaceContent>();
    m_content_root = &content;
    m_profiler->set_root_node(content.identity());

    if (enable_inspector) {
        m_inspector = &m_root->add<Inspector>(*this);
    }
}

void Surface::configure_style(float scale) {
    // reset to unscaled defaults before applying zoom to avoid accumulating ImGui rounding
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle{};
    m_content_scale = scale;

    const Theme& theme = m_theme;
    const auto nonnegative = [](float value) { return std::max(0.0f, value); };
    const auto nonnegative_size = [](ImVec2 value) { return ImVec2{std::max(0.0f, value.x), std::max(0.0f, value.y)}; };

    style.WindowRounding = nonnegative(theme.metrics.window_rounding);
    style.ChildRounding = nonnegative(theme.metrics.child_rounding);
    style.PopupRounding = nonnegative(theme.metrics.popup_rounding);
    style.TabRounding = nonnegative(theme.metrics.tab_rounding);
    style.WindowPadding = nonnegative_size(theme.metrics.window_padding);
    style.CellPadding = nonnegative_size(theme.metrics.cell_padding);
    style.FramePadding = nonnegative_size(theme.metrics.frame_padding);
    style.FrameRounding = nonnegative(theme.controls.rounding);
    style.FrameBorderSize = nonnegative(theme.metrics.frame_border_size);
    style.ItemSpacing = nonnegative_size(theme.metrics.item_spacing);
    style.ItemInnerSpacing = nonnegative_size(theme.metrics.item_inner_spacing);
    style.CircleTessellationMaxError = std::max(0.0F, theme.metrics.circle_tessellation_max_error);

    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    apply_theme_colors();
}

void Surface::apply_theme_colors() {
    const Theme& theme = m_theme;
    ImVec4* colors = ImGui::GetStyle().Colors;

    colors[ImGuiCol_WindowBg] = theme.background_color;
    colors[ImGuiCol_ChildBg] = theme.background_secondary_color;
    colors[ImGuiCol_Border] = theme.controls.border_color;
    colors[ImGuiCol_Separator] = theme.header_border_color;
    colors[ImGuiCol_Text] = theme.text_color;
    colors[ImGuiCol_TextDisabled] = theme.text_secondary_color;
    colors[ImGuiCol_Button] = theme.background_secondary_color;
    colors[ImGuiCol_ButtonHovered] = theme.background_tertiary_color;
    colors[ImGuiCol_ButtonActive] = theme.button_active_color;
    colors[ImGuiCol_Header] = theme.header_background_color;
    colors[ImGuiCol_HeaderHovered] = theme.background_tertiary_color;
    colors[ImGuiCol_HeaderActive] = theme.button_active_color;
    colors[ImGuiCol_Tab] = theme.background_tertiary_color;
    colors[ImGuiCol_TabHovered] = theme.accent_hover_color;
    colors[ImGuiCol_TabSelected] = theme.accent_color;
    colors[ImGuiCol_TabSelectedOverline] = theme.accent_color;
    colors[ImGuiCol_TabDimmed] = theme.background_tertiary_color;
    colors[ImGuiCol_TabDimmedSelected] = theme.accent_color;
    colors[ImGuiCol_TabDimmedSelectedOverline] = theme.accent_color;
    colors[ImGuiCol_FrameBg] = theme.controls.background_color;
    colors[ImGuiCol_FrameBgHovered] = theme.controls.hover_color;
    colors[ImGuiCol_FrameBgActive] = theme.controls.active_color;
    colors[ImGuiCol_PopupBg] = theme.controls.background_color;
    colors[ImGuiCol_CheckboxSelectedBg] = theme.controls.background_color;
    colors[ImGuiCol_TitleBg] = theme.background_secondary_color;
    colors[ImGuiCol_TitleBgActive] = theme.background_secondary_color;
    colors[ImGuiCol_CheckMark] = theme.controls.mark_color;
    colors[ImGuiCol_SliderGrab] = theme.controls.mark_color;
    colors[ImGuiCol_SliderGrabActive] = theme.accent_hover_color;
    colors[ImGuiCol_ScrollbarBg] = theme.scrollbar.background_color;
}

bool Surface::dispatch(UiEvent& event) {
    const ImGuiContextScope scope(m_context);
    if (m_inspector != nullptr && m_inspector->handle_input(event)) {
        return true;
    }

    const bool handled = input_router().dispatch(event);

    // close outside popups after routing the release to their triggers
    if (event.type == EventType::PointerUp && event.button == PointerButton::Left &&
        ImGui::IsPopupOpen((ImGuiID)0, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        ImGuiWindow* hovered = nullptr;
        ImGui::FindHoveredWindowEx(event.position, true, &hovered, nullptr);
        ImGui::ClosePopupsOverWindow(hovered, true);
    }

    return handled;
}

bool Surface::inspector_blocks_pointer_input() const {
    return m_inspector != nullptr && m_inspector->blocks_pointer_input();
}

void Surface::raise_inspector() {
    auto* window = ImGui::GetCurrentWindow();
    m_inspector_window = window->ID;
    ImGui::BringWindowToDisplayFront(window);
    for (const auto& popup : m_context->OpenPopupStack) {
        if (is_inspector_popup(popup.Window, m_inspector_window)) ImGui::BringWindowToDisplayFront(popup.Window);
    }
}

void Surface::preserve_app_popups() {
    const auto& popups = m_context->OpenPopupStack;
    if (std::ranges::any_of(popups, [this](const auto& popup) { return is_inspector_popup(popup.Window, m_inspector_window); })) {
        clear_saved_popups();
    } else {
        m_saved_popups.assign(popups.begin(), popups.end());
    }
}

void Surface::restore_app_popups() const {
    if (m_saved_popups.empty()) return;

    auto& popups = m_context->OpenPopupStack;
    popups.resize(static_cast<int>(m_saved_popups.size()));
    std::ranges::copy(m_saved_popups, popups.begin());
}

void Surface::clear_saved_popups() {
    m_saved_popups.clear();
}

void Surface::begin_frame() {
    m_previous_context = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(m_context);

    m_input_router.begin_frame();
    m_profiler->begin_frame();

    m_paint_state.begin_frame();
    m_effects.begin_frame();
    const ImVec2 previous_density = ImGui::GetIO().DisplayFramebufferScale;
    m_backend->begin_frame(m_theme.background_color);

    const float scale = m_scale * m_backend->content_scale();
    const ImVec2 density = ImGui::GetIO().DisplayFramebufferScale;
    if (scale != m_content_scale || density.x != previous_density.x || density.y != previous_density.y) {
        configure_style(scale);
        invalidate_measurements(*m_root);
    }

    ImGui::NewFrame();

    restore_app_popups();
    if (m_inspector != nullptr) {
        m_inspector->begin_frame();
    }
}

void Surface::frame() {
    begin_frame();
    update(ImGui::GetIO().DeltaTime);
    draw();
    end_frame();
}

void Surface::update(float dt) {
    m_root->update(dt);
}

void Surface::draw() {
    m_root->draw();
    m_paint_state.finish_frame(m_effects);
}

void Surface::end_frame() {
    m_backend->set_mouse_cursor(ImGui::GetMouseCursor());

    // finalize clipped lists added by external drawing after draw()
    m_paint_state.finish_frame(m_effects);

    ImGui::Render();
    restore_app_popups();
    clear_saved_popups();
    ImDrawData* draw_data = ImGui::GetDrawData();

    if (m_profiler->enabled()) {
        const InputRouterStats input_stats = m_input_router.stats();
        m_profiler->record_frame_metrics(input_stats.entry_count, input_stats.entry_checks);
    }

    {
        UI_PROFILE_SCOPE(m_profiler.get(), "Surface::render");
        m_profiler->record_gpu_render_ms(m_backend->render(draw_data, m_profiler->enabled()));
    }

    // collect textures after rendering while this surface's graphics context is still current
    m_runtime.textures().collect(m_context);

    m_profiler->end_frame();
    ImGui::SetCurrentContext(m_previous_context);
    m_previous_context = nullptr;
}
