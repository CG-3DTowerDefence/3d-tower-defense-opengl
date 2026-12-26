cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    message(FATAL_ERROR "请使用 CMake Preset 配置项目；Preset 会在 project() 前加载 vcpkg toolchain。")
endif()

project(TowerDefense LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenGL REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(glad CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_path(CGLTF_INCLUDE_DIR cgltf.h REQUIRED)
find_path(STB_INCLUDE_DIR stb_image.h REQUIRED PATH_SUFFIXES stb)

function(td_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    elseif(MINGW)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# 与 OpenGL 无关的纯数学/数据模块，测试目标也复用它们。
set(TD_CORE_SOURCES
    src/BossChallenge.cpp
    src/Blocking.cpp
    src/Camera.cpp
    src/Deployment.cpp
    src/Displacement.cpp
    src/Environment.cpp
    src/Game.cpp
    src/CombatCapacity.cpp
    src/HudLayout.cpp
    src/LevelMap.cpp
    src/EnemyRegistry.cpp
    src/LevelJson.cpp
    src/MapGrid.cpp
    src/Picking.cpp
    src/Resonance.cpp
    src/ResonanceField.cpp
    src/RouteField.cpp
    src/Terrain.cpp
    src/TowerCombatM1.cpp
    src/TowerCombatM2.cpp
    src/TowerCombatM3.cpp
    src/TowerCombatSnapshots.cpp
    src/TowerRange.cpp
    src/TowerRangePreview.cpp
)

add_executable(tower_defense
    src/main.cpp
    ${TD_CORE_SOURCES}
    src/Mesh.cpp
    src/DynamicLights.cpp
    src/GpuDrivenRenderer.cpp
    src/GpuTimer.cpp
    src/RenderingBenchmark.cpp
    src/DeathGhostVisual.cpp
    src/HiZPyramid.cpp
    src/Vxgi.cpp
    src/VolumetricClouds.cpp
    src/LtcAreaLights.cpp
    src/CombatVfxSystem.cpp
    src/CinematicCamera.cpp
    src/BattleHud.cpp
    src/CampaignMenu.cpp
    src/GameSettings.cpp
    src/FieldGuide.cpp
    src/GuidePreview.cpp
    src/HudRenderer.cpp
    src/IblEnvironment.cpp
    src/ImageDecode.cpp
    src/PartyMode.cpp
    src/BattleAudio.cpp
    src/PbrMaterial.cpp
    src/PbrRenderer.cpp
    src/PortalRenderer.cpp
    src/Primitives.cpp
    src/RenderDebugPanel.cpp
    src/LevelEditor.cpp
    src/LevelEditorData.cpp
    src/RenderPipeline.cpp
    src/RenderTargets.cpp
    src/BackdropManifest.cpp
    src/SceneBackdrop.cpp
    src/SceneRenderer.cpp
    src/SceneEnvironment.cpp
    src/ScreenEffects.cpp
    src/SelectionCorners.cpp
    src/Shader.cpp
    src/RingSsbo.cpp
    src/ShadowMap.cpp
    src/ShadowProjection.cpp
    src/SkinnedMesh.cpp
    src/SkinnedModel.cpp
    src/SkyAtmosphere.cpp
    src/SpotShadowAtlas.cpp
    src/StaticMesh.cpp
    src/StaticModel.cpp
    src/StaticRig.cpp
    src/TowerRigPose.cpp
    src/TowerGallery.cpp
    src/TerrainMaterials.cpp
    src/TileLights.cpp
    src/WaterFluidSim.cpp
    src/WeatherParticles.cpp
)

target_include_directories(tower_defense PRIVATE src ${CGLTF_INCLUDE_DIR})
target_include_directories(tower_defense SYSTEM PRIVATE ${STB_INCLUDE_DIR})
target_compile_definitions(tower_defense PRIVATE
    GLFW_INCLUDE_NONE
    TD_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders"
)
target_link_libraries(tower_defense PRIVATE
    glfw
    glad::glad
    imgui::imgui
    glm::glm
    OpenGL::GL
    gdi32
    winmm xaudio2 ole32
)
td_set_warnings(tower_defense)

set(TD_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets")
set(TD_RUNTIME_ASSETS "$<TARGET_FILE_DIR:tower_defense>/assets")
set(TD_RUNTIME_SHADER_FILES
    guide.vert guide.frag
    mesh.vert mesh.frag skinned.vert hud.vert hud.frag selection.vert selection.frag
    water.vert water.frag weather.vert weather.frag
    fullscreen.vert present.frag depth_preview.frag display_encode.frag shadow_depth.frag
    pbr.glsl ibl_sampling.glsl tone_mapping.glsl ibl_environment.frag ibl_irradiance.frag
    ibl_prefilter.frag ibl_brdf.frag skybox.vert skybox.frag calibration.frag
    pbr_surface.glsl shadow_sampling.glsl scene_lighting.glsl deferred_light.frag
    dynamic_lights.glsl tile_light_layout.glsl light_cull.comp tile_heatmap.frag
    bloom_downsample.frag bloom_upsample.frag ssao_depth.glsl ssao.frag ssao_bilateral.frag
    weather_particles.comp weather_gpu.vert weather_gpu.frag fxaa.frag ssr.glsl ssr_opaque.frag
    water_domain.glsl swe_flux.comp swe_integrate.comp water_tess.vert water.tesc water.tese
    spot_shadow.glsl spot_shadow_preview.comp dof_bokeh.frag ssgi.frag ssgi_filter.frag tile_pom.glsl
    taa.frag motion_blur_tilemax.frag motion_blur_neighbormax.frag motion_blur.frag
    luminance_histogram.comp luminance_adapt.comp decal.vert decal.frag
    atmosphere_common.glsl atmosphere_transmittance.comp atmosphere_multiscat.comp
    atmosphere_skyview.comp ibl_skyview.frag
    froxel_inject.comp froxel_integrate.comp froxel_apply.frag
    gpu_cull.comp mdi_mesh.vert mdi_mesh.frag mdi_shadow.vert
    backdrop_ocean.vert backdrop_ocean.frag
    backdrop_foliage.vert backdrop_foliage.frag
    backdrop_foliage_shadow.vert backdrop_foliage_shadow.frag
    backdrop_ink_peak.vert backdrop_ink_peak.frag
    backdrop_cloud_veil.vert backdrop_cloud_veil.frag
    backdrop_stargate.vert backdrop_stargate.frag
    backdrop_hologram.vert backdrop_hologram.frag
    terrain.frag swe_wetness.comp
    hiz_build.comp hiz_preview.comp
    vxgi_inject.comp vxgi_mipmap.comp vxgi_aniso_mipmap.comp vxgi_preview.comp vxgi.glsl vxgi_trace.frag vxgi_upsample.frag
    cloud_noise.comp cloud_density.glsl cloud_board.glsl cloud_shadow.glsl cloud_shadow.comp
    cloud_trace.frag cloud_composite.frag
    ltc.glsl
    vfx_particles.comp vfx_particles.vert vfx_effects.vert vfx_effects.frag wboit.glsl
    wboit_composite.frag ice_shell.vert ice_shell.frag
    mushroom_translucent.vert mushroom_jelly.frag mushroom_glass.frag
    portal_surface.vert portal_surface.frag portal_preview.frag
    ssss_blur.frag
)
list(TRANSFORM TD_RUNTIME_SHADER_FILES PREPEND "${TD_ASSETS}/shaders/")
file(GLOB TD_BUILTIN_LEVEL_FILES CONFIGURE_DEPENDS "${TD_ASSETS}/levels/*.json")
file(GLOB TD_RUNTIME_MODEL_FILES CONFIGURE_DEPENDS "${TD_ASSETS}/models/*.glb")
add_custom_target(tower_defense_assets
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${TD_RUNTIME_ASSETS}/shaders" "${TD_RUNTIME_ASSETS}/models" "${TD_RUNTIME_ASSETS}/audio" "${TD_RUNTIME_ASSETS}/levels" "${TD_RUNTIME_ASSETS}/backdrops" "${TD_RUNTIME_ASSETS}/models/backdrops"
    COMMAND ${CMAKE_COMMAND} -E rm -f
        "${TD_RUNTIME_ASSETS}/levels/classic.json" "${TD_RUNTIME_ASSETS}/levels/fungi_dam.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${TD_BUILTIN_LEVEL_FILES} "${TD_RUNTIME_ASSETS}/levels"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${TD_RUNTIME_SHADER_FILES} "${TD_RUNTIME_ASSETS}/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${TD_ASSETS}/LTC-LICENSE.txt" "${TD_RUNTIME_ASSETS}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${TD_RUNTIME_MODEL_FILES} "${TD_RUNTIME_ASSETS}/models"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${TD_ASSETS}/audio/battle" "${TD_RUNTIME_ASSETS}/audio/battle"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${TD_ASSETS}/backdrops" "${TD_RUNTIME_ASSETS}/backdrops"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${TD_ASSETS}/models/backdrops" "${TD_RUNTIME_ASSETS}/models/backdrops"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${TD_ASSETS}/audio/party-dj.mp3" "${TD_ASSETS}/audio/party-beat.txt" "${TD_ASSETS}/audio/README.md"
        "${TD_RUNTIME_ASSETS}/audio"
    VERBATIM
)
add_dependencies(tower_defense tower_defense_assets)

enable_testing()

add_executable(camera_picking_test
    tests/camera_picking_test.cpp
    ${TD_CORE_SOURCES}
)
target_include_directories(camera_picking_test PRIVATE src)
target_link_libraries(camera_picking_test PRIVATE glm::glm)
td_set_warnings(camera_picking_test)
add_test(NAME camera_picking_test COMMAND camera_picking_test)

add_executable(game_test tests/game_test.cpp ${TD_CORE_SOURCES})
target_include_directories(game_test PRIVATE src)
target_link_libraries(game_test PRIVATE glm::glm)
td_set_warnings(game_test)
add_test(NAME game_test COMMAND game_test)

add_executable(fixed_timestep_test tests/fixed_timestep_test.cpp ${TD_CORE_SOURCES})
target_include_directories(fixed_timestep_test PRIVATE src)
target_link_libraries(fixed_timestep_test PRIVATE glm::glm)
td_set_warnings(fixed_timestep_test)
add_test(NAME fixed_timestep_test COMMAND fixed_timestep_test)

add_executable(damage_ownership_test tests/damage_ownership_test.cpp ${TD_CORE_SOURCES})
target_include_directories(damage_ownership_test PRIVATE src)
target_link_libraries(damage_ownership_test PRIVATE glm::glm)
td_set_warnings(damage_ownership_test)
add_test(NAME damage_ownership_test COMMAND damage_ownership_test)

add_executable(level_persistence_safety_test tests/level_persistence_safety_test.cpp ${TD_CORE_SOURCES})
target_include_directories(level_persistence_safety_test PRIVATE src)
target_link_libraries(level_persistence_safety_test PRIVATE glm::glm)
td_set_warnings(level_persistence_safety_test)
add_test(NAME level_persistence_safety_test COMMAND level_persistence_safety_test)

add_executable(dynamic_topology_test tests/dynamic_topology_test.cpp ${TD_CORE_SOURCES})
target_include_directories(dynamic_topology_test PRIVATE src)
target_link_libraries(dynamic_topology_test PRIVATE glm::glm)
td_set_warnings(dynamic_topology_test)
add_test(NAME dynamic_topology_test COMMAND dynamic_topology_test)

add_executable(combat_lifecycle_test tests/combat_lifecycle_test.cpp ${TD_CORE_SOURCES})
target_include_directories(combat_lifecycle_test PRIVATE src)
target_link_libraries(combat_lifecycle_test PRIVATE glm::glm)
td_set_warnings(combat_lifecycle_test)
add_test(NAME combat_lifecycle_test COMMAND combat_lifecycle_test)

add_executable(enemy_registry_test tests/enemy_registry_test.cpp ${TD_CORE_SOURCES})
target_include_directories(enemy_registry_test PRIVATE src)
target_link_libraries(enemy_registry_test PRIVATE glm::glm)
td_set_warnings(enemy_registry_test)
add_test(NAME enemy_registry_test COMMAND enemy_registry_test)

add_executable(enemy_json_roundtrip_test tests/enemy_json_roundtrip_test.cpp ${TD_CORE_SOURCES})
target_include_directories(enemy_json_roundtrip_test PRIVATE src)
target_link_libraries(enemy_json_roundtrip_test PRIVATE glm::glm)
target_compile_definitions(enemy_json_roundtrip_test PRIVATE
    TD_TEST_LEVEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    TD_BUILTIN_LEVEL_DIR="${TD_ASSETS}/levels"
)
td_set_warnings(enemy_json_roundtrip_test)
add_test(NAME enemy_json_roundtrip_test COMMAND enemy_json_roundtrip_test)

add_executable(enemy_mechanics_test tests/enemy_mechanics_test.cpp ${TD_CORE_SOURCES})
target_include_directories(enemy_mechanics_test PRIVATE src)
target_link_libraries(enemy_mechanics_test PRIVATE glm::glm)
td_set_warnings(enemy_mechanics_test)
add_test(NAME enemy_mechanics_test COMMAND enemy_mechanics_test)

add_executable(freeze_control_test tests/freeze_control_test.cpp ${TD_CORE_SOURCES})
target_include_directories(freeze_control_test PRIVATE src)
target_link_libraries(freeze_control_test PRIVATE glm::glm)
td_set_warnings(freeze_control_test)
add_test(NAME freeze_control_test COMMAND freeze_control_test)

add_executable(combat_no_alloc_test tests/combat_no_alloc_test.cpp ${TD_CORE_SOURCES})
target_include_directories(combat_no_alloc_test PRIVATE src)
target_link_libraries(combat_no_alloc_test PRIVATE glm::glm)
target_compile_definitions(combat_no_alloc_test PRIVATE TD_BUILTIN_LEVEL_DIR="${TD_ASSETS}/levels")
td_set_warnings(combat_no_alloc_test)
add_test(NAME combat_no_alloc_test COMMAND combat_no_alloc_test)

add_executable(deployment_test tests/deployment_test.cpp ${TD_CORE_SOURCES})
target_include_directories(deployment_test PRIVATE src)
target_link_libraries(deployment_test PRIVATE glm::glm)
td_set_warnings(deployment_test)
add_test(NAME deployment_test COMMAND deployment_test)

add_executable(environment_test tests/environment_test.cpp ${TD_CORE_SOURCES})
target_include_directories(environment_test PRIVATE src)
target_link_libraries(environment_test PRIVATE glm::glm)
td_set_warnings(environment_test)
add_test(NAME environment_test COMMAND environment_test)

add_executable(economy_test tests/economy_test.cpp ${TD_CORE_SOURCES})
target_include_directories(economy_test PRIVATE src)
target_link_libraries(economy_test PRIVATE glm::glm)
td_set_warnings(economy_test)
add_test(NAME economy_test COMMAND economy_test)

add_executable(route_test tests/route_test.cpp ${TD_CORE_SOURCES})
target_include_directories(route_test PRIVATE src)
target_link_libraries(route_test PRIVATE glm::glm)
target_compile_definitions(route_test PRIVATE
    TD_TEST_LEVEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    TD_BUILTIN_LEVEL_DIR="${TD_ASSETS}/levels"
)
td_set_warnings(route_test)
add_test(NAME route_test COMMAND route_test)

add_executable(terrain_test tests/terrain_test.cpp ${TD_CORE_SOURCES})
target_include_directories(terrain_test PRIVATE src)
target_link_libraries(terrain_test PRIVATE glm::glm)
td_set_warnings(terrain_test)
add_test(NAME terrain_test COMMAND terrain_test)

add_executable(displacement_test tests/displacement_test.cpp ${TD_CORE_SOURCES})
target_include_directories(displacement_test PRIVATE src)
target_link_libraries(displacement_test PRIVATE glm::glm)
td_set_warnings(displacement_test)
add_test(NAME displacement_test COMMAND displacement_test)

add_executable(blocking_test tests/blocking_test.cpp ${TD_CORE_SOURCES})
target_include_directories(blocking_test PRIVATE src)
target_link_libraries(blocking_test PRIVATE glm::glm)
td_set_warnings(blocking_test)
add_test(NAME blocking_test COMMAND blocking_test)

add_executable(enemy_combat_test tests/enemy_combat_test.cpp ${TD_CORE_SOURCES})
target_include_directories(enemy_combat_test PRIVATE src)
target_link_libraries(enemy_combat_test PRIVATE glm::glm)
td_set_warnings(enemy_combat_test)
add_test(NAME enemy_combat_test COMMAND enemy_combat_test)

# 纯头文件的无依赖塔防战斗骨架测试（8 职业契约 / 限制器 / 状态机）。
add_executable(tower_combat_m1_test tests/tower_combat_m1_test.cpp)
target_include_directories(tower_combat_m1_test PRIVATE src)
td_set_warnings(tower_combat_m1_test)
add_test(NAME tower_combat_m1_test COMMAND tower_combat_m1_test)

add_executable(tower_m1_loop_test tests/tower_m1_loop_test.cpp ${TD_CORE_SOURCES})
target_include_directories(tower_m1_loop_test PRIVATE src)
target_link_libraries(tower_m1_loop_test PRIVATE glm::glm)
td_set_warnings(tower_m1_loop_test)
add_test(NAME tower_m1_loop_test COMMAND tower_m1_loop_test)

add_executable(tower_m2_mechanics_test tests/tower_m2_mechanics_test.cpp ${TD_CORE_SOURCES})
target_include_directories(tower_m2_mechanics_test PRIVATE src)
target_link_libraries(tower_m2_mechanics_test PRIVATE glm::glm)
td_set_warnings(tower_m2_mechanics_test)
add_test(NAME tower_m2_mechanics_test COMMAND tower_m2_mechanics_test)

add_executable(tower_m3_skills_test tests/tower_m3_skills_test.cpp ${TD_CORE_SOURCES})
target_include_directories(tower_m3_skills_test PRIVATE src)
target_link_libraries(tower_m3_skills_test PRIVATE glm::glm)
td_set_warnings(tower_m3_skills_test)
add_test(NAME tower_m3_skills_test COMMAND tower_m3_skills_test)

add_executable(tower_directional_range_test tests/tower_directional_range_test.cpp ${TD_CORE_SOURCES})
target_include_directories(tower_directional_range_test PRIVATE src)
target_link_libraries(tower_directional_range_test PRIVATE glm::glm)
td_set_warnings(tower_directional_range_test)
add_test(NAME tower_directional_range_test COMMAND tower_directional_range_test)

add_executable(tower_anim_bridge_test tests/tower_anim_bridge_test.cpp)
target_include_directories(tower_anim_bridge_test PRIVATE src ${CGLTF_INCLUDE_DIR})
target_compile_definitions(tower_anim_bridge_test PRIVATE
    TD_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
)
target_link_libraries(tower_anim_bridge_test PRIVATE glm::glm)
td_set_warnings(tower_anim_bridge_test)
add_test(NAME tower_anim_bridge_test COMMAND tower_anim_bridge_test)

add_executable(model_test tests/model_test.cpp src/SkinnedModel.cpp src/StaticModel.cpp src/StaticRig.cpp src/ImageDecode.cpp)
target_include_directories(model_test PRIVATE src ${CGLTF_INCLUDE_DIR})
target_include_directories(model_test SYSTEM PRIVATE ${STB_INCLUDE_DIR})
target_compile_definitions(model_test PRIVATE
    TD_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
)
target_link_libraries(model_test PRIVATE glm::glm)
td_set_warnings(model_test)
add_test(NAME model_test COMMAND model_test)

add_executable(backdrop_test tests/backdrop_test.cpp src/BackdropManifest.cpp src/MapGrid.cpp src/SkinnedModel.cpp src/StaticModel.cpp src/ImageDecode.cpp)
target_include_directories(backdrop_test PRIVATE src ${CGLTF_INCLUDE_DIR})
target_include_directories(backdrop_test SYSTEM PRIVATE ${STB_INCLUDE_DIR})
target_compile_definitions(backdrop_test PRIVATE
    TD_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
)
target_link_libraries(backdrop_test PRIVATE glm::glm)
td_set_warnings(backdrop_test)
add_test(NAME backdrop_test COMMAND backdrop_test)

# The same editor commands used by F3, without the window or drawing translation units.
add_library(editor_test_core STATIC src/LevelEditorData.cpp ${TD_CORE_SOURCES})
target_include_directories(editor_test_core PUBLIC src)
target_link_libraries(editor_test_core PUBLIC glm::glm)
td_set_warnings(editor_test_core)
add_executable(boss_challenge_test tests/boss_challenge_test.cpp)
target_link_libraries(boss_challenge_test PRIVATE editor_test_core)
target_compile_definitions(boss_challenge_test PRIVATE TD_BUILTIN_LEVEL_DIR="${TD_ASSETS}/levels")
td_set_warnings(boss_challenge_test)
add_test(NAME boss_challenge_test COMMAND boss_challenge_test)
foreach(test IN ITEMS editor_template_test editor_wave_test editor_obstacle_test)
    add_executable(${test} tests/${test}.cpp)
    target_link_libraries(${test} PRIVATE editor_test_core)
    td_set_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
endforeach()
