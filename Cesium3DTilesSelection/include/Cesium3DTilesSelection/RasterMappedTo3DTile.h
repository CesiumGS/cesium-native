#pragma once

#include <Cesium3DTilesSelection/IPrepareRendererResources.h>
#include <CesiumGeometry/Rectangle.h>
#include <CesiumGeospatial/Projection.h>
#include <CesiumRasterOverlays/RasterOverlayTile.h>
#include <CesiumUtility/IntrusivePointer.h>

#include <cstdint>
#include <memory>
#include <optional>

namespace CesiumRasterOverlays {
class ActivatedRasterOverlay;
}

namespace Cesium3DTilesSelection {

class Tile;

/**
 * @brief The result of applying a @ref CesiumRasterOverlays::RasterOverlayTile
 * to geometry.
 *
 * Instances of this class are used by a @ref Tile in order to map
 * imagery data that is given as @ref CesiumRasterOverlays::RasterOverlayTile
 * instances to the 2D region that is covered by the tile geometry.
 */
class RasterMappedTo3DTile final {
public:
  /**
   * @brief The states indicating whether the raster tile is attached to the
   * geometry.
   */
  enum class AttachmentState {
    /**
     * @brief This raster tile is not yet attached to the geometry at all.
     */
    Unattached = 0,

    /**
     * @brief This raster tile is attached to the geometry, but it is a
     * temporary, low-res version usable while the full-res version is loading.
     */
    TemporarilyAttached = 1,

    /**
     * @brief This raster tile is attached to the geometry.
     */
    Attached = 2
  };

  /**
   * @brief Creates a new instance.
   *
   * @param pRasterTile The @ref CesiumRasterOverlays::RasterOverlayTile that is
   * mapped to the geometry.
   * @param textureCoordinateIndex The index of the texture coordinates to use
   * with this mapped raster overlay.
   */
  RasterMappedTo3DTile(
      const CesiumUtility::IntrusivePointer<
          CesiumRasterOverlays::RasterOverlayTile>& pRasterTile,
      int32_t textureCoordinateIndex);

  /**
   * @brief Returns a @ref CesiumRasterOverlays::RasterOverlayTile that is
   * currently loading.
   *
   * The caller has to check the exact state of this tile, using
   * @ref Tile::getState.
   *
   * @return The tile that is loading, or `nullptr`.
   */
  CesiumRasterOverlays::RasterOverlayTile* getLoadingTile() noexcept {
    return this->_pLoadingTile.get();
  }

  /** @copydoc getLoadingTile */
  const CesiumRasterOverlays::RasterOverlayTile*
  getLoadingTile() const noexcept {
    return this->_pLoadingTile.get();
  }

  /**
   * @brief Returns the @ref CesiumRasterOverlays::RasterOverlayTile that
   * represents the imagery data that is ready to render.
   *
   * This will be `nullptr` when the tile data has not yet been loaded.
   *
   * @return The tile, or `nullptr`.
   */
  CesiumRasterOverlays::RasterOverlayTile* getReadyTile() noexcept {
    return this->_pReadyTile.get();
  }

  /** @copydoc getReadyTile */
  const CesiumRasterOverlays::RasterOverlayTile* getReadyTile() const noexcept {
    return this->_pReadyTile.get();
  }

  /**
   * @brief Returns an identifier for the texture coordinates of this tile.
   *
   * The texture coordinates for this raster are found in the glTF as an
   * attribute named `_CESIUMOVERLAY_n` where `n` is this value.
   *
   * @return The texture coordinate ID.
   */
  int32_t getTextureCoordinateID() const noexcept {
    return this->_textureCoordinateID;
  }

  /**
   * @brief Sets the texture coordinate ID.
   *
   * @see getTextureCoordinateID
   *
   * @param textureCoordinateID The ID.
   */
  void setTextureCoordinateID(int32_t textureCoordinateID) noexcept {
    this->_textureCoordinateID = textureCoordinateID;
  }

  /**
   * @brief Returns the translation that converts between the geometry texture
   * coordinates and the texture coordinates that should be used to sample this
   * raster texture.
   *
   * `rasterCoordinates = geometryCoordinates * scale + translation`
   *
   * @returns The translation.
   */
  const glm::dvec2& getTranslation() const noexcept {
    return this->_translation;
  }

  /**
   * @brief Returns the scaling that converts between the geometry texture
   * coordinates and the texture coordinates that should be used to sample this
   * raster texture.
   *
   * @see getTranslation
   *
   * @returns The scaling.
   */
  const glm::dvec2& getScale() const noexcept { return this->_scale; }

  /**
   * @brief Indicates whether this overlay tile is currently attached to its
   * owning geometry tile.
   *
   * When a raster overlay tile is attached to a geometry tile,
   * @ref IPrepareRendererResources::attachRasterInMainThread is invoked.
   * When it is detached,
   * @ref IPrepareRendererResources::detachRasterInMainThread is invoked.
   */
  AttachmentState getState() const noexcept { return this->_state; }

  /**
   * @brief Update this tile during the update of its owner.
   *
   * This is only supposed to be called by
   * `TilesetContentManager::updateDoneState`. It will return whether there is a
   * more detailed version of the raster data available.
   *
   * @param prepareRendererResources The @ref IPrepareRendererResources used to
   * create render resources for raster overlay
   * @param tile The owner tile.
   * @return The @ref
   * CesiumRasterOverlays::RasterOverlayTile::MoreDetailAvailable state.
   */
  CesiumRasterOverlays::RasterOverlayTile::MoreDetailAvailable
  update(IPrepareRendererResources& prepareRendererResources, Tile& tile);

  /**
   * @copydoc CesiumRasterOverlays::RasterOverlayTile::isMoreDetailAvailable
   */
  bool isMoreDetailAvailable() const noexcept;

  /**
   * @brief Detach the raster from the given tile.
   * @param prepareRendererResources The IPrepareRendererResources used to
   * detach raster overlay from the tile geometry
   * @param tile The owner tile.
   */
  void detachFromTile(
      IPrepareRendererResources& prepareRendererResources,
      Tile& tile) noexcept;

  /**
   * @brief Does a throttled load of the mapped @ref
   * CesiumRasterOverlays::RasterOverlayTile.
   *
   * @return If the mapped tile is already in the process of loading or it has
   * already finished loading, this method does nothing and returns true. If too
   * many loads are already in progress, this method does nothing and returns
   * false. Otherwise, it begins the asynchronous process to load the tile and
   * returns true.
   */
  bool loadThrottled() noexcept;

  /**
   * @brief Starts reloading the mapped raster overlay tile if its image is out
   * of date because the overlay was invalidated.
   *
   * See \ref CesiumRasterOverlays::ActivatedRasterOverlay::invalidate. The
   * current image stays attached to the tile until the replacement has loaded,
   * so the overlay does not flicker. If the replacement fails to load, the
   * current image is kept.
   *
   * This is only supposed to be called by
   * \ref RasterOverlayCollection::updateTileOverlays, before \ref update.
   *
   * @param maximumScreenSpaceError The maximum screen space error that is used
   * for the current tile.
   * @param tile The owner tile.
   * @param ellipsoid The \ref CesiumGeospatial::Ellipsoid.
   * @return `true` if a reload was started.
   */
  bool reloadIfInvalidated(
      double maximumScreenSpaceError,
      Tile& tile,
      const CesiumGeospatial::Ellipsoid& ellipsoid CESIUM_DEFAULT_ELLIPSOID);

  /**
   * @brief Prepares this mapping for use with new content that has replaced
   * the tile's previous content, such as a model produced by a
   * @ref GltfModifier.
   *
   * This mapping must already be detached from the previous content with
   * @ref detachFromTile, and the tile's @ref TileRenderContent must already
   * hold the new content and its
   * @ref CesiumRasterOverlays::RasterOverlayDetails.
   *
   * If the @ref CesiumRasterOverlays::RasterOverlayTile mapped by this instance
   * still covers the new content, the texture translation and scale are
   * recomputed for the new content, and the mapping can be reattached by the
   * next call to @ref update. Otherwise, this mapping should be replaced by a
   * new one created with @ref mapOverlayToTile.
   *
   * @param tile The owner tile.
   * @return true if this mapping can still be used with the new content, or
   * false if it needs to be replaced.
   */
  bool prepareForReplacedContent(const Tile& tile) noexcept;

  /**
   * @brief Creates a maping between a @ref CesiumRasterOverlays::RasterOverlay
   * and a @ref Tile.
   *
   * The returned mapping will be to a placeholder @ref
   * CesiumRasterOverlays::RasterOverlayTile if the overlay's tile provider is
   * not yet ready (i.e. it's still a placeholder) or if the overlap between the
   * tile and the raster overlay cannot yet be determined because the projected
   * rectangle of the tile is not yet known.
   *
   * Returns a pointer to the created `RasterMappedTo3DTile` in the Tile's
   * @ref Tile::getMappedRasterTiles collection. Note that this pointer may
   * become invalid as soon as another item is added to or removed from this
   * collection.
   *
   * @param maximumScreenSpaceError The maximum screen space error that is used
   * for the current tile
   * @param activatedOverlay The activated overlay to map to the tile.
   * @param tile The tile to which to map the overlay.
   * @param missingProjections The list of projections for which there are not
   * yet any texture coordiantes. On return, the given overlay's Projection may
   * be added to this collection if the Tile does not yet have texture
   * coordinates for the Projection and the Projection is not already in the
   * collection.
   * @param ellipsoid The @ref CesiumGeospatial::Ellipsoid.
   * @return A pointer the created mapping, which may be to a placeholder, or
   * nullptr if no mapping was created at all because the Tile does not overlap
   * the raster overlay.
   */
  static RasterMappedTo3DTile* mapOverlayToTile(
      double maximumScreenSpaceError,
      CesiumRasterOverlays::ActivatedRasterOverlay& activatedOverlay,
      Tile& tile,
      std::vector<CesiumGeospatial::Projection>& missingProjections,
      const CesiumGeospatial::Ellipsoid& ellipsoid CESIUM_DEFAULT_ELLIPSOID);

private:
  void computeTranslationAndScale(const Tile& tile);

  CesiumUtility::IntrusivePointer<CesiumRasterOverlays::RasterOverlayTile>
      _pLoadingTile;
  CesiumUtility::IntrusivePointer<CesiumRasterOverlays::RasterOverlayTile>
      _pReadyTile;
  int32_t _textureCoordinateID;
  glm::dvec2 _translation;
  glm::dvec2 _scale;
  AttachmentState _state;
  bool _originalFailed;
  // True while `_pLoadingTile` is a replacement for an out-of-date
  // `_pReadyTile` that remains attached in the meantime.
  bool _reloading;
  // The tile provider's invalidation generation when the current reload began.
  uint64_t _reloadGeneration;
  // Set when a reload fails, so that it isn't retried until the overlay is
  // invalidated again.
  std::optional<uint64_t> _failedReloadGeneration;
};

} // namespace Cesium3DTilesSelection
