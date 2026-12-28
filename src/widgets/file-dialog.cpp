#include <arbor/widgets/file-dialog.hpp>

#include <arbor/style/theme.hpp>
#include <arbor/surface.hpp>
#include <arbor/widgets/text.hpp>
#include <arbor/widgets/button.hpp>

using namespace ui;

static std::string utf8_path(const std::filesystem::path& path) {
    const auto bytes = path.u8string();
    return {bytes.begin(), bytes.end()};
}

class FileDialogButton final : public ButtonWidget {
public:
    FileDialogButton() : ButtonWidget("select a file", {grow(), fit()}) {}

protected:
    void apply_theme_defaults(const Theme& theme) override {
        ButtonWidget::apply_theme_defaults(theme);
        style()
            .background_color(theme.background_tertiary_color)
            .border(BorderEdge{theme.controls.border_thickness, BorderType::Dashed})
            .border_color(theme.controls.border_color);
    }

    ButtonStyle default_widget_style(const Theme& theme) const override {
        auto appearance = ButtonStyle::from_theme(theme);
        appearance.hover_background = theme.background_secondary_color;
        appearance.pressed_background = theme.background_secondary_color;
        appearance.flash = theme.background_secondary_color;
        return appearance;
    }
};

FileDialogWidget::FileDialogWidget(std::string label, LabelPlacement placement, std::string id)
    : Widget(std::move(id), "FileDialog", InputMode::None), m_label(add<TextWidget>(std::move(label))),
      m_button(add<FileDialogButton>()) {
    set_size({grow(), fit()});
    m_button.set_text_alignment({0.0F, 0.5F}).set_text_overflow(TextOverflow::Ellipsis);
    m_button.on_click([this] { show_dialog(m_operation, m_options); });
    m_label_placement = placement;
    update_label_layout();
}

void FileDialogWidget::apply_theme_defaults(const Theme& theme) {
    Container::apply_theme_defaults(theme);
    style().font_size(theme.controls.font_size).padding({}).border(BorderEdge{0.0f, BorderType::None});
    m_label_spacing = {theme.metrics.item_inner_spacing.x, theme.metrics.item_spacing.y};
    update_label_layout();
}

FileDialogResult FileDialogWidget::show_dialog(FileDialogOperation operation, const FileDialogOptions& options) {
    FileDialogResult result = surface().file_dialog().show(operation, options);
    if (result.accepted()) {
        if (!result.paths.empty()) set_value(utf8_path(result.paths.front()));
        if (m_on_select) m_on_select(result);
    }
    return result;
}

FileDialogWidget& FileDialogWidget::set_label(std::string label, LabelPlacement placement) {
    m_label.set_text(std::move(label));
    m_label_placement = placement;
    update_label_layout();
    return *this;
}

void FileDialogWidget::update_label_layout() {
    const bool inline_label = m_label_placement == LabelPlacement::Inline;
    set_content_alignment({0.0F, inline_label ? 0.5F : 0.0F});
    m_label.set_visible(!m_label.empty());
    set_label_layout(m_label_placement, m_label_spacing);
}

FileDialogWidget& FileDialogWidget::set_operation(FileDialogOperation operation) {
    m_operation = operation;
    return *this;
}

FileDialogWidget& FileDialogWidget::set_options(FileDialogOptions options) {
    m_options = std::move(options);
    return *this;
}

FileDialogWidget& FileDialogWidget::on_select(std::function<void(const FileDialogResult&)> callback) {
    m_on_select = std::move(callback);
    return *this;
}

const std::string& FileDialogWidget::value() const {
    return m_value;
}

bool FileDialogWidget::set_value(std::string_view value) {
    if (m_value == value) return false;

    m_value = value;
    m_button.set_text(m_value.empty() ? m_placeholder : m_value);
    notify_change();
    return true;
}

FileDialogWidget& FileDialogWidget::set_placeholder(std::string placeholder) {
    m_placeholder = std::move(placeholder);
    if (m_value.empty()) m_button.set_text(m_placeholder);
    return *this;
}
