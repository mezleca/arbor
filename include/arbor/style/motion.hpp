#pragma once

#include "tween/animator.hpp"
#include "values.hpp"

namespace ui {
    template <typename T>
    class StyleMotion {
    public:
        void update(const T& target, TransitionSpec transition, float dt) {
            if (!m_initialized || transition.duration <= 0.0f) {
                m_value.set(target);
                m_initialized = true;
                return;
            }
            m_value.tick(Value<T>{target, transition}, dt);
        }

        T sample(const T& target, TransitionSpec transition) const {
            // use the live paint target before the first update or when motion is disabled
            return m_initialized && transition.duration > 0.0f ? m_value.value : target;
        }

    private:
        Value<T> m_value;
        bool m_initialized = false;
    };

    class StylePulse {
    public:
        StylePulse() = default;
        StylePulse(const StylePulse&) = delete;
        StylePulse& operator=(const StylePulse&) = delete;

        void play(float hold, TransitionSpec decay) {
            m_animator.cancel();
            m_value = 1.0f;
            m_animator.animate().delay(hold).to(m_value, 0.0f, decay);
        }

        void update(float dt) {
            if (m_animator.transitioning()) m_animator.update(dt);
        }

        float value() const {
            return m_value;
        }

    private:
        float m_value = 0.0f;
        Animator m_animator;
    };
} // namespace ui
