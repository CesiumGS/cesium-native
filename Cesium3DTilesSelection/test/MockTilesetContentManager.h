#pragma once

#include <Cesium3DTilesSelection/Tile.h>

namespace Cesium3DTilesSelection {
class MockTilesetContentManagerTestFixture {
public:
  static void setTileLoadState(
      Cesium3DTilesSelection::Tile& tile,
      Cesium3DTilesSelection::TileLoadState loadState);

  static void setTileShouldContinueUpdating(
      Cesium3DTilesSelection::Tile& tile,
      bool shouldContinueToBeUpdating);

  static void setTileContent(
      Cesium3DTilesSelection::Tile& tile,
      Cesium3DTilesSelection::TileContent&& content);

  static bool getMightHaveLatentChildren(const Tile& tile) {
    return tile.getMightHaveLatentChildren();
  }
};

} // namespace Cesium3DTilesSelection
