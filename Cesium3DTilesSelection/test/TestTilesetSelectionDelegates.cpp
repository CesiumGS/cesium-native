#include "SimplePrepareRendererResource.h"
#include "TilesetLoaderTestUtility.h"
#include "TilesetSelectionTestUtility.h"

#include <Cesium3DTilesSelection/Tile.h>
#include <Cesium3DTilesSelection/TileContent.h>
#include <Cesium3DTilesSelection/TileLoadResult.h>
#include <Cesium3DTilesSelection/Tileset.h>
#include <Cesium3DTilesSelection/TilesetContentLoader.h>
#include <Cesium3DTilesSelection/TilesetExternals.h>
#include <Cesium3DTilesSelection/ViewState.h>
#include <Cesium3DTilesSelection/ViewUpdateResult.h>
#include <CesiumAsync/AsyncSystem.h>
#include <CesiumAsync/Future.h>
#include <CesiumAsync/Promise.h>
#include <CesiumGeospatial/BoundingRegion.h>
#include <CesiumGeospatial/Cartographic.h>
#include <CesiumGeospatial/GlobeRectangle.h>
#include <CesiumGeospatial/S2CellBoundingVolume.h>
#include <CesiumNativeTests/SimpleAssetAccessor.h>
#include <CesiumNativeTests/SimpleAssetRequest.h>
#include <CesiumNativeTests/SimpleAssetResponse.h>
#include <CesiumNativeTests/SimpleTaskProcessor.h>
#include <CesiumNativeTests/readFile.h>
#include <CesiumTilesetJson/GroupMetadata.h>
#include <CesiumTilesetJson/Schema.h>

#include <doctest/doctest.h>
#include <glm/exponential.hpp>
#include <glm/ext/vector_double2.hpp>
#include <glm/ext/vector_double3.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace CesiumAsync;
using namespace Cesium3DTilesSelection;
using namespace CesiumGeospatial;
using namespace CesiumUtility;
using namespace CesiumTilesetJson;
using namespace CesiumNativeTests;

namespace {
auto testDataPath =
    std::filesystem::path(Cesium3DTilesSelection_TEST_DATA_DIR) / "1.1";

class FixedDepthDelegate
    : public Cesium3DTilesSelection::ViewStateMeasureDelegate {
public:
  FixedDepthDelegate(uint32_t depthLimit)
      : _depthErrorMeasure(std::exp2(-int32_t(depthLimit))) {}

  double
  computeSelectionMeasure(const ViewState&, const Tile&, double, uint32_t depth)
      const override {
    return std::exp2(-int32_t(depth));
  }

  double getDepthErrorMeasure() const { return this->_depthErrorMeasure; }

private:
  double _depthErrorMeasure;
};

class GroupSelectorDelegate : public ViewStateVisibilityDelegate {
public:
  GroupSelectorDelegate(int64_t group) : _group(group) {}

  bool isContentVisible(const ViewState&, const Tile& tile) const override {
    return !tile.getGroup() || *tile.getGroup() == _group;
  }

private:
  int64_t _group;
};

void attachGroupDelegateToViewState(ViewState& viewState, int64_t group) {
  viewState.setVisibilityDelegate(
      std::make_shared<GroupSelectorDelegate>(group));
}
} // namespace

TEST_CASE("Test view state measure delegate") {
  std::filesystem::path path = testDataPath / "AdditiveThreeLevels";
  std::vector<std::string> files{"tileset.json", "content.b3dm"};

  std::shared_ptr<SimpleAssetAccessor> mockAssetAccessor =
      std::make_shared<SimpleAssetAccessor>(
          createMockCompletedRequests(path, files));
  TilesetExternals tilesetExternals{
      mockAssetAccessor,
      std::make_shared<SimplePrepareRendererResource>(),
      AsyncSystem(std::make_shared<SimpleTaskProcessor>()),
      nullptr};

  // Load until complete
  BoundingRegion viewStateRegion(
      GlobeRectangle(-1.4, .7, -1.2, .5),
      0.0,
      100.0,
      Ellipsoid::WGS84);
  auto loadTiles = [&](Tileset& tileset, ViewState& viewState) {
    ViewUpdateResult updateResult;
    do {
      updateResult =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();
    } while (tileset.getNumberOfTilesLoaded() == 0 ||
             tileset.computeLoadProgress() < 100.0f);
    return updateResult;
  };
  {
    // create tileset and call updateView() to give it a chance to load
    auto pFixedDepthDelegate = std::make_shared<FixedDepthDelegate>(0);
    TilesetOptions options{};
    options.maximumScreenSpaceError =
        pFixedDepthDelegate->getDepthErrorMeasure();

    Tileset tileset(tilesetExternals, "tileset.json", options);
    // create tileset and call updateView() to give it a chance to load
    initializeTileset(tileset, createRandomViewState());
    ViewState viewState{viewStateRegion, pFixedDepthDelegate};
    ViewUpdateResult updateResult = loadTiles(tileset, viewState);
    CHECK_EQ(updateResult.tilesToRenderThisFrame.size(), 2);
  }
  {
    // create tileset and call updateView() to give it a chance to load
    auto pFixedDepthDelegate = std::make_shared<FixedDepthDelegate>(1);
    TilesetOptions options{};
    options.maximumScreenSpaceError =
        pFixedDepthDelegate->getDepthErrorMeasure();
    Tileset tileset(tilesetExternals, "tileset.json", options);
    initializeTileset(tileset, createRandomViewState());
    ViewState viewState{viewStateRegion, pFixedDepthDelegate};
    ViewUpdateResult updateResult = loadTiles(tileset, viewState);
    CHECK_EQ(updateResult.tilesToRenderThisFrame.size(), 3);
  }
}

TEST_CASE("Test additive refinement with groups sanity check") {
  std::filesystem::path path = testDataPath / "Groups";
  std::vector<std::string> files{
      "tileset-nogroup.json",
      "tileset2.json",
      "parent.b3dm",
      "lr.b3dm",
      "ul.b3dm",
      "ur.b3dm",
      "tileset3/tileset3.json",
      "tileset3/ll.b3dm"};

  std::shared_ptr<SimpleAssetAccessor> mockAssetAccessor =
      std::make_shared<SimpleAssetAccessor>(
          createMockCompletedRequests(path, files));
  TilesetExternals tilesetExternals{
      mockAssetAccessor,
      std::make_shared<SimplePrepareRendererResource>(),
      AsyncSystem(std::make_shared<SimpleTaskProcessor>()),
      nullptr};

  // create tileset and call updateView() to give it a chance to load
  Tileset tileset(tilesetExternals, "tileset-nogroup.json");
  initializeTileset(tileset, createRandomViewState());

  // root is external tileset. Since its content is loading, we won't know if it
  // has children or not
  const Tile* pTilesetJson = tileset.getRootTile();
  REQUIRE(pTilesetJson);
  CHECK(pTilesetJson->getChildren().size() == 1);

  const Tile* pGroupsRoot = &pTilesetJson->getChildren()[0];
  REQUIRE(pGroupsRoot->getChildren().size() == 1);
  CHECK(pGroupsRoot->getState() == TileLoadState::ContentLoading);

  const Tile* pRoot = &pGroupsRoot->getChildren()[0];
  CHECK(pRoot->getChildren().size() == 0);
  CHECK(pRoot->getState() == TileLoadState::Unloaded);

  SUBCASE("Load external tilesets in child") {
    ViewState viewState = zoomToTileset(tileset);

    {
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();

      const std::vector<Tile::ConstPointer>& ttr =
          result.tilesToRenderThisFrame;
      CHECK(ttr.size() == 2);
    }
    // 1st frame. Root and its child will be
    // rendered because they meet SSE, even though they're not loaded yet.
    {
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();

      const std::vector<Tile::ConstPointer>& ttr =
          result.tilesToRenderThisFrame;
      CHECK(ttr.size() == 2);

      CHECK(pRoot->getState() == TileLoadState::Done);
      CHECK(!doesTileMeetSSE(viewState, *pRoot, tileset));
      CHECK(pRoot->getChildren().size() == 1);
      CHECK(std::find(ttr.begin(), ttr.end(), pGroupsRoot) != ttr.end());

      const Tile& parentB3DM = pRoot->getChildren().front();
      CHECK(parentB3DM.getState() == TileLoadState::ContentLoading);
      CHECK(!doesTileMeetSSE(viewState, parentB3DM, tileset));
      CHECK(parentB3DM.getChildren().size() == 4);

      for (const Tile& child : parentB3DM.getChildren()) {
        CHECK(child.getState() == TileLoadState::ContentLoading);
        CHECK(doesTileMeetSSE(viewState, child, tileset));
      }

      CHECK(result.tilesFadingOut.size() == 0);

      CHECK(result.tilesVisited == 8);
      CHECK(result.workerThreadTileLoadQueueLength == 5);
      CHECK(result.tilesCulled == 0);
      CHECK(result.culledTilesVisited == 0);
    }

    // 2nd frame
    {
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();

      const std::vector<Tile::ConstPointer>& ttr =
          result.tilesToRenderThisFrame;
      CHECK(ttr.size() == 4);

      // root is done loading and rendered.
      CHECK(pRoot->getState() == TileLoadState::Done);
      CHECK(!doesTileMeetSSE(viewState, *pRoot, tileset));
      CHECK(pRoot->getChildren().size() == 1);
      CHECK(std::find(ttr.begin(), ttr.end(), pRoot) != ttr.end());

      // root's child is done loading and rendered, too.
      const Tile& parentB3DM = pRoot->getChildren().front();
      CHECK(parentB3DM.getState() == TileLoadState::Done);
      CHECK(!doesTileMeetSSE(viewState, parentB3DM, tileset));
      CHECK(parentB3DM.getChildren().size() == 4);
      CHECK(std::find(ttr.begin(), ttr.end(), &parentB3DM) != ttr.end());

      for (const Tile& child : parentB3DM.getChildren()) {
        // parentB3DM's children are all done loading
        CHECK(child.getState() == TileLoadState::Done);

        if (*std::get_if<std::string>(&child.getTileID()) !=
            "tileset3/tileset3.json") {
          CHECK(doesTileMeetSSE(viewState, child, tileset));
        } else {
          // external tilesets get unconditionally refined
          CHECK(pRoot->getUnconditionallyRefine());

          // expect the children to meet sse and begin loading the content,
          // while also getting rendered.
          CHECK(child.getChildren().size() == 1);
          CHECK(
              doesTileMeetSSE(viewState, child.getChildren().front(), tileset));
          CHECK(
              child.getChildren().front().getState() ==
              TileLoadState::ContentLoading);
        }
      }

      CHECK(result.tilesFadingOut.size() == 0);

      CHECK(result.tilesVisited == 9);
      CHECK(result.workerThreadTileLoadQueueLength == 1);
      CHECK(result.tilesCulled == 0);
      CHECK(result.culledTilesVisited == 0);
    }

    // 3rd frame. All the children finish loading. All should be rendered now
    {
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();

      CHECK(result.tilesToRenderThisFrame.size() == 4);

      CHECK(result.tilesFadingOut.size() == 0);

      CHECK(result.tilesVisited == 9);
      CHECK(result.workerThreadTileLoadQueueLength == 0);
      CHECK(result.tilesCulled == 0);
      CHECK(result.culledTilesVisited == 0);
    }
  }
}

TEST_CASE("Test additive refinement with groups") {
  std::filesystem::path path = testDataPath / "Groups";
  std::vector<std::string> files{
      "tileset.json",
      "tileset2.json",
      "parent.b3dm",
      "lr.b3dm",
      "ul.b3dm",
      "ur.b3dm",
      "tileset3/tileset3.json",
      "tileset3/ll.b3dm"};

  std::shared_ptr<SimpleAssetAccessor> mockAssetAccessor =
      std::make_shared<SimpleAssetAccessor>(
          createMockCompletedRequests(path, files));
  TilesetExternals tilesetExternals{
      mockAssetAccessor,
      std::make_shared<SimplePrepareRendererResource>(),
      AsyncSystem(std::make_shared<SimpleTaskProcessor>()),
      nullptr};

  // create tileset and call updateView() to give it a chance to load
  Tileset tileset(tilesetExternals, "tileset.json");
  ViewState viewState = createRandomViewState();
  attachGroupDelegateToViewState(viewState, 1);
  initializeTileset(tileset, viewState);

  // root is external tileset. Since its content is loading, we won't know if it
  // has children or not
  const Tile* pTilesetJson = tileset.getRootTile();
  REQUIRE(pTilesetJson);
  CHECK(pTilesetJson->getChildren().size() == 1);

  const Tile* pGroupsRoot = &pTilesetJson->getChildren()[0];
  REQUIRE(pGroupsRoot->getChildren().size() == 2);
  CHECK(pGroupsRoot->getState() == TileLoadState::ContentLoading);

  const Tile* pRoot = &pGroupsRoot->getChildren()[1];
  CHECK(pRoot->getChildren().size() == 0);
  CHECK(pRoot->getState() == TileLoadState::Unloaded);

  // First, test that the single tile will load.
  SUBCASE("Load tile in group 0") {
    viewState = zoomToTileset(tileset);
    attachGroupDelegateToViewState(viewState, 0);
    {
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();
      const std::vector<Tile::ConstPointer>& ttr =
          result.tilesToRenderThisFrame;
      CHECK(ttr.size() == 2);
    }
  }

  // The external tileset branch hasn't been touched.
  CHECK(pRoot->getState() == TileLoadState::Unloaded);
  CHECK(pRoot->getChildren().size() == 0);

  SUBCASE("Load external tilesets in group 1") {
    viewState = zoomToTileset(tileset);
    attachGroupDelegateToViewState(viewState, 1);

    {
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();

      const std::vector<Tile::ConstPointer>& ttr =
          result.tilesToRenderThisFrame;
      CHECK(ttr.size() == 2);
    }
    // 1st frame. Root and its child will be
    // rendered because they meet SSE, even though they're not loaded yet.
    {
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();

      const std::vector<Tile::ConstPointer>& ttr =
          result.tilesToRenderThisFrame;
      CHECK(ttr.size() == 2);

      CHECK(pRoot->getState() == TileLoadState::Done);
      CHECK(!doesTileMeetSSE(viewState, *pRoot, tileset));
      CHECK(pRoot->getChildren().size() == 1);
      CHECK(std::find(ttr.begin(), ttr.end(), pGroupsRoot) != ttr.end());

      const Tile& parentB3DM = pRoot->getChildren().front();
      CHECK(parentB3DM.getState() == TileLoadState::ContentLoading);
      CHECK(!doesTileMeetSSE(viewState, parentB3DM, tileset));
      CHECK(parentB3DM.getChildren().size() == 4);

      for (const Tile& child : parentB3DM.getChildren()) {
        CHECK(child.getState() == TileLoadState::ContentLoading);
        CHECK(doesTileMeetSSE(viewState, child, tileset));
      }

      CHECK(result.tilesFadingOut.size() == 0);

      CHECK(result.tilesVisited == 9);
      CHECK(result.workerThreadTileLoadQueueLength == 5);
      CHECK(result.tilesCulled == 0);
      CHECK(result.culledTilesVisited == 0);
    }

    // 2nd frame
    {
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();

      const std::vector<Tile::ConstPointer>& ttr =
          result.tilesToRenderThisFrame;
      CHECK(ttr.size() == 4);

      // root is done loading and rendered.
      CHECK(pRoot->getState() == TileLoadState::Done);
      CHECK(!doesTileMeetSSE(viewState, *pRoot, tileset));
      CHECK(pRoot->getChildren().size() == 1);
      CHECK(std::find(ttr.begin(), ttr.end(), pRoot) != ttr.end());

      // root's child is done loading and rendered, too.
      const Tile& parentB3DM = pRoot->getChildren().front();
      CHECK(parentB3DM.getState() == TileLoadState::Done);
      CHECK(!doesTileMeetSSE(viewState, parentB3DM, tileset));
      CHECK(parentB3DM.getChildren().size() == 4);
      CHECK(std::find(ttr.begin(), ttr.end(), &parentB3DM) != ttr.end());

      for (const Tile& child : parentB3DM.getChildren()) {
        // parentB3DM's children are all done loading and are rendered.
        CHECK(child.getState() == TileLoadState::Done);

        if (*std::get_if<std::string>(&child.getTileID()) !=
            "tileset3/tileset3.json") {
          CHECK(doesTileMeetSSE(viewState, child, tileset));
        } else {
          // external tilesets get unconditionally refined
          CHECK(pRoot->getUnconditionallyRefine());

          // expect the children to meet sse and begin loading the content,
          // while also getting rendered.
          CHECK(child.getChildren().size() == 1);
          CHECK(
              doesTileMeetSSE(viewState, child.getChildren().front(), tileset));
          CHECK(
              child.getChildren().front().getState() ==
              TileLoadState::ContentLoading);
        }
      }

      CHECK(result.tilesFadingOut.size() == 0);

      CHECK(result.tilesVisited == 10);
      CHECK(result.workerThreadTileLoadQueueLength == 1);
      CHECK(result.tilesCulled == 0);
      CHECK(result.culledTilesVisited == 0);
    }

    // 3rd frame. All the children finish loading. All should be rendered now
    {
      ViewUpdateResult result =
          tileset.updateViewGroup(tileset.getDefaultViewGroup(), {viewState});
      tilesetExternals.asyncSystem.dispatchMainThreadTasks();
      tileset.loadTiles();

      CHECK(result.tilesToRenderThisFrame.size() == 4);

      CHECK(result.tilesFadingOut.size() == 0);

      CHECK(result.tilesVisited == 10);
      CHECK(result.workerThreadTileLoadQueueLength == 0);
      CHECK(result.tilesCulled == 0);
      CHECK(result.culledTilesVisited == 0);
    }
  }
}
