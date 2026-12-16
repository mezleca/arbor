#include <arbor/imgui/effects/effects.hpp>
#include <arbor/imgui/paint-state.hpp>

#include <imgui.h>
#include <algorithm>
#include <cstring>

using namespace ui;

struct registeredEffect {
    ui::EffectDefinition definition;
    std::size_t command_size;
    std::size_t command_alignment;
    uint32_t id;
    bool initialized;
};

struct queuedEffectCommand {
    EffectRender render;
    void* user_data;
    const void* command;
};

static void replay_effect_command(const ImDrawList* draw_list, const ImDrawCmd* draw_command) {
    queuedEffectCommand command;
    std::memcpy(&command, draw_command->UserCallbackData, sizeof(command));
    command.render(command.user_data, draw_list, draw_command, command.command);
}

EffectRegistry::EffectRegistry() = default;

EffectRegistry::~EffectRegistry() = default;

EffectPass EffectRegistry::register_effect(EffectDefinition definition, std::size_t command_size, std::size_t command_alignment) {
    if (definition.render == nullptr || command_size == 0 || command_alignment == 0) {
        return {};
    }

    if (m_initialized && definition.initialize != nullptr && !definition.initialize(definition.user_data)) {
        return {};
    }

    if (m_next_id == 0) {
        m_next_id = 1;
    }

    const uint32_t id = m_next_id++;
    m_entries.push_back({definition, command_size, command_alignment, id, m_initialized});
    return {this, id};
}

bool EffectRegistry::unregister_effect(EffectPass pass) {
    if (pass.m_registry != this) {
        return false;
    }

    const uint32_t id = pass.m_id;
    const auto iterator = std::ranges::find(m_entries, id, &registeredEffect::id);
    if (iterator == m_entries.end()) {
        return false;
    }

    if (iterator->initialized && iterator->definition.shutdown != nullptr) {
        iterator->definition.shutdown(iterator->definition.user_data);
    }
    for (EffectPass& slot : m_slots) {
        if (slot.m_id == id) {
            slot = {};
        }
    }
    m_entries.erase(iterator);
    return true;
}

bool EffectRegistry::initialize() {
    if (m_initialized) {
        return true;
    }

    for (auto& entry : m_entries) {
        // roll back the initialized effects if this one fails
        if (entry.definition.initialize != nullptr && !entry.definition.initialize(entry.definition.user_data)) {
            shutdown();
            return false;
        }

        entry.initialized = true;
    }

    m_initialized = true;
    return true;
}

void EffectRegistry::begin_frame() {
    if (!m_initialized) {
        return;
    }

    // reuse command allocations across frames
    m_command_memory.release();

    for (const auto& entry : m_entries) {
        if (entry.definition.begin_frame != nullptr) {
            entry.definition.begin_frame(entry.definition.user_data);
        }
    }
}

void EffectRegistry::shutdown() {
    for (auto iterator = m_entries.rbegin(); iterator != m_entries.rend(); ++iterator) {
        if (!iterator->initialized) {
            continue;
        }

        if (iterator->definition.shutdown != nullptr) {
            iterator->definition.shutdown(iterator->definition.user_data);
        }
        iterator->initialized = false;
    }

    m_initialized = false;
    m_command_memory.release();
    m_command_pool.release();
}

void* EffectRegistry::enqueue_command(ImDrawList& draw_list, uint32_t id, const void* command, std::size_t size) const {
    if (!m_initialized || command == nullptr) {
        return nullptr;
    }

    const auto entry = std::ranges::find(m_entries, id, &registeredEffect::id);
    if (entry == m_entries.end() || size != entry->command_size) {
        return nullptr;
    }

    void* copied_command = m_command_memory.allocate(size, entry->command_alignment);
    std::memcpy(copied_command, command, size);
    queuedEffectCommand queued{entry->definition.render, entry->definition.user_data, copied_command};
    draw_list.AddCallback(replay_effect_command, &queued, sizeof(queued));

    // restore the active rounded clip after ImGui resets the shader program
    if (id != m_slots[static_cast<std::size_t>(EffectSlot::Clip)].m_id) {
        draw_list.AddCallback(ImDrawCallback_ResetRenderState, nullptr);
        effect(EffectSlot::Clip).submit(draw_list, ClipCommand{.restore = true});
    }

    return copied_command;
}
