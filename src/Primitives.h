#pragma once

#include "MapGrid.h"
#include "Mesh.h"

Mesh CreateTileMapMesh(const MapGrid& grid);
Mesh CreateFloorMarkersMesh(const MapGrid& grid);
Mesh CreateCubeMesh(float halfExtent);
Mesh CreateCellHighlightMesh(float tileSize);
Mesh CreateWaterMesh(const MapGrid& grid);
Mesh CreateIceShellMesh();
Mesh CreateWindArrowMesh();
