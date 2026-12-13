#pragma once

#include "LevelMap.h"
#include "Mesh.h"

Mesh CreateTileMapMesh(const MapGrid& grid);
Mesh CreateBoxMarkersMesh(const MapGrid& grid);
Mesh CreateFloorMarkersMesh(const MapGrid& grid);
Mesh CreateCubeMesh(float halfExtent);
Mesh CreateCalibrationSphere();
Mesh CreateCellHighlightMesh(float tileSize);
// Procedural open-frame gate used by the ground spawn / air spawn / goal markers.
// 12 structural beams (open interior) plus a restrained inner bottom frame.
Mesh CreateHollowCubeFrameMesh(float outerSize = 0.86F, float beamThickness = 0.075F);
// Small emissive energy core (octahedron) drawn floating inside the open frame.
Mesh CreateHollowCubeCoreMesh(float radius = 0.12F);
Mesh CreateWaterMesh(const MapGrid& grid);
Mesh CreateIceShellMesh();
Mesh CreateFlatPolygonMesh(int sides, bool filled);
Mesh CreateFlatRingMesh(int sides, float arcRadians);
Mesh CreateWindArrowMesh();
Mesh CreateScenePropMesh(ScenePropKind kind);
inline constexpr glm::vec3 kSearchlightHead{0.0F, 1.06F, 0.18F};
inline constexpr glm::vec3 kSearchlightDirection{0.0F, -0.42F, 0.907524F};
