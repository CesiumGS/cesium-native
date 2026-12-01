#include <Cesium3DTiles/BoundingVolume.h>
#include <Cesium3DTilesSelection/GltfModifierState.h>
#include <Cesium3DTilesSelection/IPrepareRendererResources.h>
#include <Cesium3DTilesSelection/RasterMappedTo3DTile.h>
#include <Cesium3DTilesSelection/Tile.h>
#include <Cesium3DTilesSelection/TileContent.h>
#include <Cesium3DTilesSelection/TilesetExternals.h>
#include <CesiumGeospatial/BoundingRegion.h>
#include <CesiumGeospatial/Ellipsoid.h>
#include <CesiumGeospatial/Projection.h>
#include <CesiumRasterOverlays/ActivatedRasterOverlay.h>
#include <CesiumRasterOverlays/RasterOverlayDetails.h>
#include <CesiumRasterOverlays/RasterOverlayTileProvider.h>
#include <CesiumRasterOverlays/RasterOverlayUtilities.h>
#include <CesiumUtility/Assert.h>
#include <CesiumUtility/IntrusivePointer.h>
#include <CesiumUtility/Tracing.h>

#include <glm/ext/vector_double4.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

using namespace Cesium3DTiles;
using namespace Cesium3DTilesSelection;
using namespace CesiumGeometry;
using namespace CesiumGeospatial;
using namespace CesiumRasterOverlays;
using namespace CesiumUtility;

namespace {

// Find the given overlay in the given tile.
RasterOverlayTile* findTileOverlay(Tile& tile, const RasterOverlay& overlay) {
  std::vector<RasterMappedTo3DTile>& tiles = tile.getMappedRasterTiles();
  auto parentTileIt = std::find_if(
      tiles.begin(),
      tiles.end(),
      [&overlay](RasterMappedTo3DTile& raster) noexcept {
        RasterOverlayTile* pReady = raster.getReadyTile();
        if (pReady == nullptr)
          return false;

        return &pReady->getTileProvider().getOwner() == &overlay;
      });
  if (parentTileIt != tiles.end()) {
    RasterMappedTo3DTile& mapped = *parentTileIt;

    // Prefer the loading tile if there is one.
    if (mapped.getLoadingTile()) {
      return mapped.getLoadingTile();
    } else {
      return mapped.getReadyTile();
    }
  }

  return nullptr;
}

} // namespace

namespace Cesium3DTilesSelection {

RasterMappedTo3DTile::RasterMappedTo3DTile(
    const CesiumUtility::IntrusivePointer<RasterOverlayTile>& pRasterTile,
    int32_t textureCoordinateIndex)
    : _pLoadingTile(pRasterTile),
      _pReadyTile(nullptr),
      _textureCoordinateID(textureCoordinateIndex),
      _translation(0.0, 0.0),
      _scale(1.0, 1.0),
      _state(AttachmentState::Unattached),
      _originalFailed(false),
      _reloading(false),
      _reloadGeneration(0),
      _failedReloadGeneration() {
  CESIUM_ASSERT(this->_pLoadingTile != nullptr);
}

RasterOverlayTile::MoreDetailAvailable RasterMappedTo3DTile::update(
    IPrepareRendererResources& prepareRendererResources,
    Tile& tile) {
  CESIUM_ASSERT(this->_pLoadingTile != nullptr || this->_pReadyTile != nullptr);

  auto const isTileUpToDate = [](Tile const& testedTile) {
    const TileRenderContent* pRenderContent =
        testedTile.getContent().getRenderContent();
    return testedTile.getState() == TileLoadState::Done && pRenderContent &&
           pRenderContent->getGltfModifierState() == GltfModifierState::Idle;
  };

  const auto attachReadyTile = [this, &prepareRendererResources, &tile]() {
    this->_pReadyTile->loadInMainThread();

    prepareRendererResources.attachRasterInMainThread(
        tile,
        this->getTextureCoordinateID(),
        *this->_pReadyTile,
        this->_pReadyTile->getRendererResources(),
        this->getTranslation(),
        this->getScale());

    this->_state = this->_pLoadingTile ? AttachmentState::TemporarilyAttached
                                       : AttachmentState::Attached;
  };

  if (this->_reloading) {
    if (this->_pLoadingTile == nullptr ||
        this->_pLoadingTile->getState() ==
            RasterOverlayTile::LoadState::Failed) {
      // The replacement failed to load, so keep using the current image, and
      // don't try again until something else is invalidated.
      this->_failedReloadGeneration = this->_reloadGeneration;
      this->_pLoadingTile = nullptr;
      this->_reloading = false;
      // If the ready tile was detached because the tile's content was replaced,
      // the code below attaches it again.
      if (this->_state != AttachmentState::Unattached) {
        this->_state = AttachmentState::Attached;
      }
    } else if (
        this->_pLoadingTile->getState() <
            RasterOverlayTile::LoadState::Loaded ||
        !isTileUpToDate(tile)) {
      // Either the replacement is still loading, or it can't be attached yet
      // because a GltfModifier is being applied to the tile. The ready tile
      // stays attached in the meantime. Make sure a load that was throttled
      // earlier gets started.
      this->loadThrottled();

      // The ready tile will have been detached if the tile's content was
      // replaced.
      if (this->_pReadyTile && this->_state == AttachmentState::Unattached &&
          isTileUpToDate(tile)) {
        attachReadyTile();
      }

      return this->_pReadyTile
                 ? this->_pReadyTile->isMoreDetailAvailable()
                 : RasterOverlayTile::MoreDetailAvailable::Unknown;
    } else {
      // The replacement is ready. The code below swaps it in for the ready
      // tile.
      this->_reloading = false;
    }
  }

  if (this->getState() == AttachmentState::Attached) {
    return !this->_originalFailed && this->_pReadyTile &&
                   this->_pReadyTile->isMoreDetailAvailable() !=
                       RasterOverlayTile::MoreDetailAvailable::No
               ? RasterOverlayTile::MoreDetailAvailable::Yes
               : RasterOverlayTile::MoreDetailAvailable::No;
  }

  // If the loading tile has failed, try its parent's loading tile.
  Tile* pTile = &tile;
  while (this->_pLoadingTile &&
         this->_pLoadingTile->getState() ==
             RasterOverlayTile::LoadState::Failed &&
         pTile) {
    // Note when our original tile fails to load so that we don't report more
    // data available. This means - by design - we won't upsample for a failed
    // raster overlay tile. However, each real (non-upsampled) geometry tile
    // will have raster overlay images mapped to it, even if the parent geometry
    // tile's images already failed to load.
    this->_originalFailed = true;

    pTile = pTile->getParent();
    if (pTile) {
      RasterOverlayTile* pOverlayTile = findTileOverlay(
          *pTile,
          this->_pLoadingTile->getTileProvider().getOwner());
      if (pOverlayTile) {
        this->_pLoadingTile = pOverlayTile;
      }
    }
  }

  // If the loading tile is now ready, make it the ready tile.
  if (this->_pLoadingTile &&
      this->_pLoadingTile->getState() >= RasterOverlayTile::LoadState::Loaded) {
    // Unattach the old tile
    if (this->_pReadyTile && this->getState() != AttachmentState::Unattached) {
      prepareRendererResources.detachRasterInMainThread(
          tile,
          this->getTextureCoordinateID(),
          *this->_pReadyTile,
          this->_pReadyTile->getRendererResources());
      this->_state = AttachmentState::Unattached;
    }

    // Mark the loading tile ready.
    this->_pReadyTile = this->_pLoadingTile;
    this->_pLoadingTile = nullptr;

    // Compute the translation and scale for the new tile.
    this->computeTranslationAndScale(tile);
  }

  // Find the closest ready ancestor tile.
  if (this->_pLoadingTile) {
    CesiumUtility::IntrusivePointer<RasterOverlayTile> pCandidate;

    pTile = tile.getParent();
    while (pTile) {
      pCandidate = findTileOverlay(
          *pTile,
          this->_pLoadingTile->getTileProvider().getOwner());
      if (pCandidate &&
          pCandidate->getState() >= RasterOverlayTile::LoadState::Loaded &&
          isTileUpToDate(*pTile)) {
        break;
      }
      pTile = pTile->getParent();
    }

    if (pCandidate &&
        pCandidate->getState() >= RasterOverlayTile::LoadState::Loaded &&
        isTileUpToDate(*pTile) && this->_pReadyTile != pCandidate) {
      if (this->getState() != AttachmentState::Unattached) {
        prepareRendererResources.detachRasterInMainThread(
            tile,
            this->getTextureCoordinateID(),
            *this->_pReadyTile,
            this->_pReadyTile->getRendererResources());
        this->_state = AttachmentState::Unattached;
      }

      this->_pReadyTile = pCandidate;

      // Compute the translation and scale for the new tile.
      this->computeTranslationAndScale(tile);
    } else if (
        pCandidate == nullptr && this->_pReadyTile == nullptr &&
        this->_pLoadingTile->getState() ==
            RasterOverlayTile::LoadState::Failed) {
      // This overlay tile failed to load, and there are no better candidates
      // available. So mark this failed tile ready so that it doesn't block the
      // entire tileset from rendering.
      this->_pReadyTile = this->_pLoadingTile;
      this->_pLoadingTile = nullptr;
      this->_state = AttachmentState::Attached;
    }
  }

  // Attach the ready tile if it's not already attached.
  if (this->_pReadyTile &&
      this->getState() == RasterMappedTo3DTile::AttachmentState::Unattached &&
      isTileUpToDate(tile)) {
    attachReadyTile();
  }

  CESIUM_ASSERT(this->_pLoadingTile != nullptr || this->_pReadyTile != nullptr);

  // TODO: check more precise raster overlay tile availability, rather than just
  // max level?
  if (this->_pLoadingTile) {
    return RasterOverlayTile::MoreDetailAvailable::Unknown;
  }

  if (!this->_originalFailed && this->_pReadyTile) {
    return this->_pReadyTile->isMoreDetailAvailable();
  } else {
    return RasterOverlayTile::MoreDetailAvailable::No;
  }
}

bool RasterMappedTo3DTile::isMoreDetailAvailable() const noexcept {
  // While reloading, the ready tile is this tile's own, so it still determines
  // whether more detail is available.
  return (!_pLoadingTile || _reloading) && !_originalFailed && _pReadyTile &&
         _pReadyTile->isMoreDetailAvailable() ==
             RasterOverlayTile::MoreDetailAvailable::Yes;
}

void RasterMappedTo3DTile::detachFromTile(
    IPrepareRendererResources& prepareRendererResources,
    Tile& tile) noexcept {
  if (this->getState() == AttachmentState::Unattached) {
    return;
  }

  if (!this->_pReadyTile) {
    return;
  }

  // Failed tiles aren't attached with the renderer, so don't detach them,
  // either.
  if (this->_pReadyTile->getState() != RasterOverlayTile::LoadState::Failed) {
    prepareRendererResources.detachRasterInMainThread(
        tile,
        this->getTextureCoordinateID(),
        *this->_pReadyTile,
        this->_pReadyTile->getRendererResources());
  }

  this->_state = AttachmentState::Unattached;
}

namespace {

bool coversRectangle(
    const RasterOverlayTile& overlayTile,
    const Rectangle& rectangle) {
  const Rectangle& overlayRectangle = overlayTile.getRectangle();
  const glm::dvec2& pixels = overlayTile.getTargetScreenPixels();

  // Allow the geometry to extend past the image by up to half a texel, so that
  // numerical noise doesn't force an unnecessary reload of the imagery.
  const double toleranceX =
      pixels.x > 0.0 ? 0.5 * overlayRectangle.computeWidth() / pixels.x : 0.0;
  const double toleranceY =
      pixels.y > 0.0 ? 0.5 * overlayRectangle.computeHeight() / pixels.y : 0.0;

  Rectangle allowedOverlayRectangle = Rectangle(
      overlayRectangle.minimumX - toleranceX,
      overlayRectangle.minimumY - toleranceY,
      overlayRectangle.maximumX + toleranceX,
      overlayRectangle.maximumY + toleranceY);

  return allowedOverlayRectangle.fullyContains(rectangle);
}

} // namespace

bool RasterMappedTo3DTile::prepareForReplacedContent(
    const Tile& tile) noexcept {
  RasterOverlayTile* pOwnTile =
      this->_pLoadingTile ? this->_pLoadingTile.get() : this->_pReadyTile.get();
  if (!pOwnTile) {
    return false;
  }

  if (this->_reloading && this->_pReadyTile &&
      pOwnTile->getState() == RasterOverlayTile::LoadState::Failed) {
    // The reload failed, so `update` will go back to the ready tile. A failed
    // tile's rectangle is empty, so it can't be used to check coverage.
    pOwnTile = this->_pReadyTile.get();
  }

  if (pOwnTile->getState() == RasterOverlayTile::LoadState::Placeholder) {
    // Placeholders are replaced with real tiles, using the tile's current
    // content, by RasterOverlayCollection::updateTileOverlays.
    return true;
  }

  const TileRenderContent* pRenderContent =
      tile.getContent().getRenderContent();
  if (!pRenderContent) {
    return false;
  }

  const Rectangle* pRectangle =
      pRenderContent->getRasterOverlayDetails()
          .findRectangleForOverlayProjection(
              pOwnTile->getTileProvider().getProjection());
  if (!pRectangle || !coversRectangle(*pOwnTile, *pRectangle)) {
    return false;
  }

  if (this->_pReadyTile) {
    if (this->_pReadyTile->getState() == RasterOverlayTile::LoadState::Failed) {
      // A failed tile is considered attached without ever being given to the
      // renderer. See `update`.
      if (!this->_pLoadingTile) {
        this->_state = AttachmentState::Attached;
      }
    } else {
      this->computeTranslationAndScale(tile);
    }
  }

  return true;
}

bool RasterMappedTo3DTile::loadThrottled() noexcept {
  CESIUM_TRACE("RasterMappedTo3DTile::loadThrottled");
  RasterOverlayTile* pLoading = this->getLoadingTile();
  if (!pLoading) {
    return true;
  }

  ActivatedRasterOverlay& activated = pLoading->getActivatedOverlay();
  return activated.loadTileThrottled(*pLoading);
}

bool RasterMappedTo3DTile::reloadIfInvalidated(
    double maximumScreenSpaceError,
    Tile& tile,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {
  // A loading tile, if any, is the one that will eventually be shown, so that's
  // the one to check. Otherwise, check the tile we're showing.
  RasterOverlayTile* pCurrent =
      this->_pLoadingTile ? this->_pLoadingTile.get() : this->_pReadyTile.get();
  if (pCurrent == nullptr) {
    return false;
  }

  // After a load failure, the ready tile may belong to an ancestor. That
  // ancestor's own mapping takes care of reloading it.
  if (this->_pLoadingTile == nullptr && this->_originalFailed) {
    return false;
  }

  ActivatedRasterOverlay& activated = pCurrent->getActivatedOverlay();
  if (!activated.isTileInvalidated(*pCurrent)) {
    return false;
  }

  RasterOverlayTileProvider* pProvider = activated.getTileProvider();
  const TileRenderContent* pRenderContent =
      tile.getContent().getRenderContent();
  if (pProvider == nullptr || pRenderContent == nullptr) {
    return false;
  }

  // If reloading already failed and nothing was invalidated since, keep the
  // current image rather than retrying every frame.
  const uint64_t generation = pProvider->getInvalidationGeneration();
  if (this->_pLoadingTile == nullptr &&
      this->_failedReloadGeneration == generation) {
    return false;
  }

  // Request a new tile the same way mapOverlayToTile does for a loaded tile.
  const Projection& projection = pProvider->getProjection();
  const RasterOverlayDetails& overlayDetails =
      pRenderContent->getRasterOverlayDetails();
  const Rectangle* pRectangle =
      overlayDetails.findRectangleForOverlayProjection(projection);
  if (pRectangle == nullptr) {
    return false;
  }

  const glm::dvec2 screenPixels =
      RasterOverlayUtilities::computeDesiredScreenPixels(
          tile.getNonZeroGeometricError(),
          maximumScreenSpaceError,
          projection,
          *pRectangle,
          ellipsoid);
  IntrusivePointer<RasterOverlayTile> pReplacement =
      activated.getTile(*pRectangle, screenPixels);
  if (pReplacement == nullptr) {
    return false;
  }

  const bool replacingReadyTile = this->_pLoadingTile == nullptr;
  this->_pLoadingTile = pReplacement;
  this->_reloadGeneration = generation;
  this->_failedReloadGeneration.reset();

  if (replacingReadyTile || this->_reloading) {
    // Keep showing the ready tile until the replacement has loaded. If it was
    // detached because the tile's content was replaced, `update` reattaches it.
    this->_reloading = true;
    if (this->_state != AttachmentState::Unattached) {
      this->_state = AttachmentState::TemporarilyAttached;
    }
  }

  this->loadThrottled();
  return true;
}

namespace {

std::optional<Rectangle> getPreciseRectangleFromBoundingVolume(
    const Projection& projection,
    const BoundingVolume& boundingVolume) {
  const BoundingRegion* pRegion =
      getBoundingRegionFromBoundingVolume(boundingVolume);
  if (!pRegion) {
    return std::nullopt;
  }

  // Currently _all_ supported projections can have a rectangle precisely
  // determined from a bounding region. This may not be true, however, for
  // projections we add in the future where X is not purely a function of
  // longitude or Y is not purely a function of latitude.
  return projectRectangleSimple(projection, pRegion->getRectangle());
}

int32_t addProjectionToList(
    std::vector<Projection>& projections,
    const Projection& projection) {
  auto it = std::find(projections.begin(), projections.end(), projection);
  if (it == projections.end()) {
    projections.emplace_back(projection);
    return int32_t(projections.size()) - 1;
  } else {
    return int32_t(it - projections.begin());
  }
}

RasterMappedTo3DTile* addRealTile(
    Tile& tile,
    ActivatedRasterOverlay& activatedOverlay,
    const Rectangle& rectangle,
    const glm::dvec2& screenPixels,
    int32_t textureCoordinateIndex) {
  IntrusivePointer<RasterOverlayTile> pTile =
      activatedOverlay.getTile(rectangle, screenPixels);
  if (!pTile) {
    return nullptr;
  } else {
    return &tile.getMappedRasterTiles().emplace_back(
        pTile,
        textureCoordinateIndex);
  }
}

} // namespace

/*static*/ RasterMappedTo3DTile* RasterMappedTo3DTile::mapOverlayToTile(
    double maximumScreenSpaceError,
    ActivatedRasterOverlay& activatedOverlay,
    Tile& tile,
    std::vector<Projection>& missingProjections,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {
  if (activatedOverlay.getTileProvider() == nullptr) {
    // Provider not created yet, so add a placeholder tile.
    return &tile.getMappedRasterTiles().emplace_back(
        activatedOverlay.getPlaceholderTile(),
        -1);
  }

  const Projection& projection =
      activatedOverlay.getTileProvider()->getProjection();

  // If the tile is loaded, use the precise rectangle computed from the content.
  const TileContent& content = tile.getContent();
  const TileRenderContent* pRenderContent = content.getRenderContent();
  if (pRenderContent) {
    const RasterOverlayDetails& overlayDetails =
        pRenderContent->getRasterOverlayDetails();
    const Rectangle* pRectangle =
        overlayDetails.findRectangleForOverlayProjection(projection);
    if (pRectangle) {
      // We have a rectangle and texture coordinates for this projection.
      int32_t index =
          int32_t(pRectangle - &overlayDetails.rasterOverlayRectangles[0]);
      const glm::dvec2 screenPixels =
          RasterOverlayUtilities::computeDesiredScreenPixels(
              tile.getNonZeroGeometricError(),
              maximumScreenSpaceError,
              projection,
              *pRectangle,
              ellipsoid);
      return addRealTile(
          tile,
          activatedOverlay,
          *pRectangle,
          screenPixels,
          index);
    } else {
      // We don't have a precise rectangle for this projection, which means the
      // tile was loaded before we knew we needed this projection. We'll need to
      // reload the tile (later).
      int32_t existingIndex =
          int32_t(overlayDetails.rasterOverlayProjections.size());
      int32_t textureCoordinateIndex =
          existingIndex + addProjectionToList(missingProjections, projection);
      return &tile.getMappedRasterTiles().emplace_back(
          activatedOverlay.getPlaceholderTile(),
          textureCoordinateIndex);
    }
  }

  // Maybe we can derive a precise rectangle from the bounding volume.
  int32_t textureCoordinateIndex =
      addProjectionToList(missingProjections, projection);
  std::optional<Rectangle> maybeRectangle =
      getPreciseRectangleFromBoundingVolume(
          activatedOverlay.getTileProvider()->getProjection(),
          tile.getBoundingVolume());
  if (maybeRectangle) {
    const glm::dvec2 screenPixels =
        RasterOverlayUtilities::computeDesiredScreenPixels(
            tile.getNonZeroGeometricError(),
            maximumScreenSpaceError,
            projection,
            *maybeRectangle,
            ellipsoid);
    return addRealTile(
        tile,
        activatedOverlay,
        *maybeRectangle,
        screenPixels,
        textureCoordinateIndex);
  } else {
    // No precise rectangle yet, so return a placeholder for now.
    return &tile.getMappedRasterTiles().emplace_back(
        activatedOverlay.getPlaceholderTile(),
        textureCoordinateIndex);
  }
}

void RasterMappedTo3DTile::computeTranslationAndScale(const Tile& tile) {
  if (!this->_pReadyTile) {
    // This shouldn't happen
    CESIUM_ASSERT(false);
    return;
  }

  const TileRenderContent* pRenderContent =
      tile.getContent().getRenderContent();
  if (!pRenderContent) {
    return;
  }

  const RasterOverlayDetails& overlayDetails =
      pRenderContent->getRasterOverlayDetails();
  const RasterOverlayTileProvider& tileProvider =
      this->_pReadyTile->getTileProvider();

  const Projection& projection = tileProvider.getProjection();
  const std::vector<Projection>& projections =
      overlayDetails.rasterOverlayProjections;
  const std::vector<Rectangle>& rectangles =
      overlayDetails.rasterOverlayRectangles;

  auto projectionIt =
      std::find(projections.begin(), projections.end(), projection);
  if (projectionIt == projections.end()) {
    return;
  }

  int32_t projectionIndex = int32_t(projectionIt - projections.begin());
  if (projectionIndex < 0 || size_t(projectionIndex) >= rectangles.size()) {
    return;
  }

  const Rectangle& geometryRectangle = rectangles[size_t(projectionIndex)];

  const CesiumGeometry::Rectangle imageryRectangle =
      this->_pReadyTile->getRectangle();

  glm::dvec4 translationAndScale =
      RasterOverlayUtilities::computeTranslationAndScale(
          geometryRectangle,
          imageryRectangle);

  this->_translation = glm::dvec2(translationAndScale.x, translationAndScale.y);
  this->_scale = glm::dvec2(translationAndScale.z, translationAndScale.w);
}

} // namespace Cesium3DTilesSelection
