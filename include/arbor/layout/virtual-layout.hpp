#pragma once

#include "container.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <utility>

namespace ui {
    class VirtualLayout : public Container {
    public:
        /// return a direct child that stays alive through drawing
        /// reuse it across calls to preserve its state
        using ItemProvider = std::function<Node&(size_t)>;

        explicit VirtualLayout(std::string id, float item_height);

        /// a nonzero count requires an existing or supplied provider
        VirtualLayout& set_items(size_t count, ItemProvider provider = {});
        VirtualLayout& set_item_height(float height);
        VirtualLayout& set_spacing(float spacing) override;

        /// requests extra rows on both sides of the visible range
        VirtualLayout& set_overscan(size_t count) {
            m_overscan = count;
            return *this;
        }

        /// zero clears the extra height
        /// throws for an invalid index or a negative or nonfinite offset
        VirtualLayout& set_extra_offset(size_t index, float offset);
        float extra_offset(size_t index) const;
        VirtualLayout& clear_extra_offsets();

        size_t item_count() const {
            return m_item_count;
        }

    protected:
        void on_measure() override;
        ImVec2 measure_content(ImVec2 available) const override;
        void draw_children() override;
        bool paint() override;

    private:
        using ItemRange = std::pair<size_t, size_t>;

        float content_height() const;
        size_t item_boundary(float position, bool end) const;
        void draw_range(size_t first, size_t count, float height, float width, ItemRange buffer);

        float m_item_height = 1.0F;
        float m_spacing = 0.0F;
        float m_extra_height = 0.0F;
        size_t m_item_count = 0;
        size_t m_overscan = 0;
        ItemProvider m_item_provider;
        std::map<size_t, float> m_extra_offsets;
    };
} // namespace ui
