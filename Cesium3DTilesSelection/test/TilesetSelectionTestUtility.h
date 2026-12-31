#pragma once

#include "TilesetGltfLoader.h"
#include "TilesetJsonLoader.h"

#include <CesiumNativeTests/SimpleAssetAccessor.h>
#include <CesiumNativeTests/SimpleAssetRequest.h>

#include <filesystem>
#include <memory>
#include <string>

namespace Cesium3DTilesSelection {
class ViewState;
class Tile;
class Tileset;

/**
 * @brief Determines whether a tile meets the screen space error (SSE) threshold
 * in the given view.
 */
bool doesTileMeetSSE(
    const ViewState& viewState,
    const Tile& tile,
    const Tileset& tileset);

/**
 * @brief Creates a random view state so that a tileset can be triggered to
 * load.
 */
ViewState createRandomViewState();

/**
 * @brief Creates a view state that is zoomed on the given tile.
 */
ViewState zoomToTile(const Tile& tile);

/**
 * @brief Creates a view state that is zoomed on the given tileset.
 */
ViewState zoomToTileset(const Tileset& tileset);

/**
 * @brief Triggers initial loading of a given tileset with the given view.
 */
void initializeTileset(Tileset& tileset, const ViewState& viewState);

} // namespace Cesium3DTilesSelection
