#pragma once

#include "widget.hpp"
#include "value.hpp"
#include "../style/widget-style.hpp"

#include <string>

namespace ui {
    class ColorPickerPopup;
    class ColorPickerPreviewNode;
    class ColorPickerControlsNode;
    class TextWidget;

    struct ColorPickerStyle {
        std::optional<Color> hover_border;
        std::optional<Color> active_border;
        TransitionSpec transition{};

        static ColorPickerStyle from_theme(const Theme& theme);
    };

    class ColorPickerWidget : public Widget {
    public:
        explicit ColorPickerWidget(
            WidgetValue<Color> value = {}, std::string label = {}, LabelPlacement placement = LabelPlacement::Above,
            std::string id = {}
        );

        ColorPickerWidget& set_label(std::string label, LabelPlacement placement = LabelPlacement::Above);
        ColorPickerWidget& set_widget_style(std::optional<ColorPickerStyle> style);
        const ColorPickerStyle& widget_style() const;
        bool set_color(const Color& color);
        const Color& color() const {
            return m_value.value();
        }

        ColorPickerWidget& set_alpha_visible(bool visible);
        void open();
        void close();

        bool is_open() const {
            return m_open;
        }

        TextWidget& label();
        Widget& preview();
        Container& popup();
        const TextWidget& label() const;
        const Widget& preview() const;
        const Container& popup() const;

    protected:
        void apply_theme_defaults(const Theme& theme) override;

    private:
        friend class ColorPickerPopup;
        friend class ColorPickerControlsNode;
        friend class ColorPickerPreviewNode;

        bool native_popup_open() const;

        WidgetValue<Color> m_value;
        WidgetStyle<ColorPickerStyle> m_widget_style;
        TextWidget* m_label_node = nullptr;
        ColorPickerPreviewNode* m_preview = nullptr;
        ColorPickerPopup* m_popup = nullptr;
        bool m_open = false;
        bool m_alpha_visible = true;
        LabelPlacement m_label_placement = LabelPlacement::Above;
        ImVec2 m_label_spacing = {8.0F, 10.0F};
    };
} // namespace ui
