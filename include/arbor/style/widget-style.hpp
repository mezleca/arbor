#pragma once

#include <optional>
#include <utility>

namespace ui {
    template <typename Definition>
    class WidgetStyle {
    public:
        void set_default(Definition style) {
            m_default = std::move(style);
        }

        /// replaces the complete definition; nullopt resumes following theme defaults.
        void set_override(std::optional<Definition> style) {
            m_override = std::move(style);
        }

        const Definition& get() const {
            return m_override ? *m_override : m_default;
        }

    private:
        Definition m_default{};
        std::optional<Definition> m_override;
    };
} // namespace ui
