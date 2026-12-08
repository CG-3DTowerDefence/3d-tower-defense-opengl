#include "CinematicCamera.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
struct Shot { glm::vec3 eye, look; float focus; };

// Clockwise orbit with a low water shot, skyline, structures, and tactical overview.
constexpr std::array<Shot, 4> kClassicShots{{
    {{-5.4F, 2.65F, 5.40F}, {-2.0F, 0.45F, -0.10F}, 0.38F},
    {{-10.7F, 4.15F, -1.6F}, {0.0F, 2.55F, -0.6F}, 0.12F},
    {{-0.2F, 4.20F, -5.8F}, {-0.50F, 0.92F, 0.50F}, 0.95F},
    {{13.8F, 17.5F, 10.4F}, {0.0F, 0.40F, 0.0F}, 0.0F},
}};

// Fungi Old Dam 3-tier tour: (1) close orbit around high-dam Cyan Portal A looking into valley,
// (2) swoop past the 2-story concrete spillway waterfall, (3) Emerald stained-glass & thin-wall VXGI,
// (4) grand 3-tier twilight dam overview.
constexpr std::array<Shot, 4> kFungiDamShots{{
    {{-4.6F, 3.05F, 2.35F}, {-4.5F, 2.15F, -0.55F}, 0.80F},
    {{-1.8F, 2.80F, 5.10F}, {-4.6F, 1.05F,  1.20F}, 0.45F},
    {{ 3.8F, 3.35F, -4.10F}, { 0.4F, 0.85F, -0.40F}, 0.68F},
    {{13.2F, 16.5F, 10.20F}, {-0.2F, 0.90F,  0.00F}, 0.0F},
}};

template<class T>
T CatmullRom(T a, T b, T c, T d, float t) {
    return 0.5F * (2.0F*b + t * ((c-a) + t * ((2.0F*a-5.0F*b+4.0F*c-d) +
                  t * (3.0F*b-a-3.0F*c+d))));
}
}

void CinematicCamera::Toggle(Camera& camera) {
    if (Stop(camera)) return;
    m_startEye = camera.Position();
    m_startLook = camera.Target();
    m_elapsed = 0.0F;
    m_enter = 0.0F;
    m_active = true;
    camera.HoldView();
}

bool CinematicCamera::Stop(Camera& camera) {
    if (!m_active) return false;
    m_active = false;
    camera.EndCinematicPose();
    return true;
}

void CinematicCamera::Update(Camera& camera, float dt, bool paused, const CinematicControls& controls,
                             LevelId level) {
    if (!m_active || (paused && !controls.continuePaused)) return;
    const auto& shots = (level == LevelId::FungiOldDam) ? kFungiDamShots : kClassicShots;
    m_enter = std::min(1.0F, m_enter + dt * 0.78F);
    m_elapsed = std::fmod(m_elapsed + dt * controls.speed, kLength);
    const float pos = m_elapsed * 4.0F / kLength;
    const auto i = static_cast<std::size_t>(pos) % shots.size();
    const float t = pos - std::floor(pos);
    const auto& a = shots[(i+3)%4];
    const auto& b = shots[i];
    const auto& c = shots[(i+1)%4];
    const auto& d = shots[(i+2)%4];
    auto eye = CatmullRom(a.eye,b.eye,c.eye,d.eye,t);
    eye.y = std::max(2.65F, eye.y);
    const auto target = CatmullRom(a.look,b.look,c.look,d.look,t);
    const float fade = m_enter * m_enter * (3.0F - 2.0F*m_enter);
    const float focus = fade * std::clamp(CatmullRom(a.focus,b.focus,c.focus,d.focus,t),0.0F,1.0F);
    camera.SetCinematicPose(glm::mix(m_startEye,eye,fade),glm::mix(m_startLook,target,fade), focus);
}
