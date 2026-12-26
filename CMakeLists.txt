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

# 无窗口模块只依赖数据和数学库。地图网格也供背景清单使用，无需引入战斗逻辑。
add_library(td_grid STATIC src/MapGrid.cpp)
target_include_directories(td_grid PUBLIC src)
target_link_libraries(td_grid PUBLIC glm::glm)
td_set_warnings(td_grid)

add_library(td_core STATIC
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
target_link_libraries(td_core PUBLIC td_grid)
td_set_warnings(td_core)

# F3 和编辑器测试共用数据层，窗口和绘制代码保留在 tower_defense。
add_library(editor_test_core STATIC src/LevelEditorData.cpp)
target_link_libraries(editor_test_core PUBLIC td_core)
td_set_warnings(editor_test_core)

add_library(td_backdrop STATIC src/BackdropManifest.cpp)
target_link_libraries(td_backdrop PUBLIC td_grid)
td_set_warnings(td_backdrop)

# cgltf 和 stb 的实现各编译一次，静态链接时按需提取模型和骨骼代码。
add_library(td_model_data STATIC
    src/ImageDecode.cpp
    src/SkinnedModel.cpp
    src/StaticModel.cpp
    src/StaticRig.cpp
)
target_include_directories(td_model_data PUBLIC src PRIVATE ${CGLTF_INCLUDE_DIR})
target_include_directories(td_model_data SYSTEM PRIVATE ${STB_INCLUDE_DIR})
target_link_libraries(td_model_data PUBLIC glm::glm)
td_set_warnings(td_model_data)

add_executable(tower_defense
    src/main.cpp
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
    src/PartyMode.cpp
    src/BattleAudio.cpp
    src/PbrMaterial.cpp
    src/PbrRenderer.cpp
    src/PortalRenderer.cpp
    src/Primitives.cpp
    src/RenderDebugPanel.cpp
    src/LevelEditor.cpp
    src/RenderPipeline.cpp
    src/RenderTargets.cpp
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
    src/SkyAtmosphere.cpp
    src/SpotShadowAtlas.cpp
    src/StaticMesh.cpp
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
    editor_test_core
    td_backdrop
    td_model_data
    glfw
    glad::glad
    imgui::imgui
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

# 每个测试保留独立的入口和进程。路径宏只作用于读取它们的测试源码。
function(td_add_test name)
    add_executable(${name} tests/${name}.cpp)
    target_include_directories(${name} PRIVATE src)
    if(ARGN)
        target_link_libraries(${name} PRIVATE ${ARGN})
    endif()
    td_set_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

td_add_test(camera_picking_test td_core)
td_add_test(game_test td_core)
td_add_test(fixed_timestep_test td_core)
td_add_test(damage_ownership_test td_core)
td_add_test(level_persistence_safety_test td_core)
td_add_test(dynamic_topology_test td_core)
td_add_test(combat_lifecycle_test td_core)
td_add_test(enemy_registry_test td_core)
td_add_test(enemy_json_roundtrip_test td_core)
td_add_test(enemy_mechanics_test td_core)
td_add_test(freeze_control_test td_core)
td_add_test(combat_no_alloc_test td_core)
td_add_test(deployment_test td_core)
td_add_test(environment_test td_core)
td_add_test(economy_test td_core)
td_add_test(route_test td_core)
td_add_test(terrain_test td_core)
td_add_test(displacement_test td_core)
td_add_test(blocking_test td_core)
td_add_test(enemy_combat_test td_core)

# 纯头文件契约测试，不链接核心库或 GLM。
td_add_test(tower_combat_m1_test)
td_add_test(tower_m1_loop_test td_core)
td_add_test(tower_m2_mechanics_test td_core)
td_add_test(tower_m3_skills_test td_core)
td_add_test(tower_directional_range_test td_core)

# 动画桥测试自带 CGLTF_IMPLEMENTATION，保持与模型库隔离。
td_add_test(tower_anim_bridge_test glm::glm)
target_include_directories(tower_anim_bridge_test PRIVATE ${CGLTF_INCLUDE_DIR})
td_add_test(model_test td_model_data)
td_add_test(backdrop_test td_backdrop td_model_data)

td_add_test(boss_challenge_test td_core)
td_add_test(editor_template_test editor_test_core)
td_add_test(editor_wave_test editor_test_core)
td_add_test(editor_obstacle_test editor_test_core)

foreach(test IN ITEMS enemy_json_roundtrip_test route_test)
    target_compile_definitions(${test} PRIVATE TD_TEST_LEVEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
endforeach()
foreach(test IN ITEMS enemy_json_roundtrip_test route_test combat_no_alloc_test boss_challenge_test)
    target_compile_definitions(${test} PRIVATE TD_BUILTIN_LEVEL_DIR="${TD_ASSETS}/levels")
endforeach()
foreach(test IN ITEMS tower_anim_bridge_test model_test backdrop_test)
    target_compile_definitions(${test} PRIVATE TD_ASSET_DIR="${TD_ASSETS}")
endforeach()
