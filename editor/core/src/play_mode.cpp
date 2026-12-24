#include "crimson/editor/play_mode.hpp"

#include <utility>

#include <crimson/runtime/input_service.hpp>

namespace crimson::editor
{
    void PlayMode::Start(std::span<const StartScene> scenes, const InputActions& actions)
    {
        OpenGameScene(m_scene.Content, scenes, m_assets);
        m_scene.TopId = scenes.back().Root.Get<IdComponent>().Id;

        m_game.emplace(m_scene.Content);
        m_game->Engine().LendService(m_assets);
        AddInput(m_game->Engine(), m_input, m_window, actions);
    }

    void PlayMode::Stop()
    {
        // A game's scene can't be cleared
        m_game.reset();
        m_scene.Content.Clear();
        m_paused = false;
        m_step = false;
    }

    void PlayMode::Update(float deltaTime, const Input& input)
    {
        if (!m_game)
            return;

        m_input = input;

        if (!m_paused)
            m_game->RunFrame(deltaTime);
        else if (std::exchange(m_step, false))
            m_game->RunFrame(GameTiming{}.Step);
    }

    double PlayMode::Seconds() const
    {
        return m_game ? m_game->Engine().FindService<Time>()->Elapsed : 0.0;
    }
}
