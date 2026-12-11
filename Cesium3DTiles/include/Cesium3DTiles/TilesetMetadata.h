#pragma once

#include <Cesium3DTiles/Library.h>
#include <CesiumAsync/SharedFuture.h>
#include <CesiumGltf/ExtensionExtStructuralMetadata.h>
#include <CesiumGltf/Schema.h>
#include <CesiumGltf/Statistics.h>
#include <CesiumTilesetJson/Asset.h>
#include <CesiumTilesetJson/GroupMetadata.h>
#include <CesiumTilesetJson/Properties.h>
#include <CesiumTilesetJson/Statistics.h>
#include <CesiumUtility/ExtensibleObject.h>
#include <CesiumUtility/IntrusivePointer.h>

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace CesiumAsync {
class AsyncSystem;
class IAssetAccessor;
} // namespace CesiumAsync

namespace Cesium3DTiles {

/**
 * @brief Holds the metadata associated with a @ref Tileset or an external
 * tileset.
 */
class CESIUM3DTILES_API TilesetMetadata
    : public CesiumUtility::ExtensibleObject {
public:
  /**
   * @brief Metadata about the entire tileset. Holds properties from 3D
   * Tiles 1.0 to 2.0.
   */
  struct Asset {
    /**
     * @brief The 3D Tiles version. The version defines the JSON schema for the
     * tileset JSON and the base set of tile formats.
     */
    std::string version;

    /**
     * @brief Application-specific version of this tileset, e.g., for when an
     * existing tileset is updated.
     */
    std::optional<std::string> tilesetVersion;
  };

  ~TilesetMetadata() noexcept;

  /**
   * @brief Metadata about the entire tileset.
   */
  CesiumTilesetJson::Asset asset;

  /**
   * @brief A dictionary object of metadata about per-feature properties.
   */
  std::unordered_map<std::string, CesiumTilesetJson::Properties> properties;

  /**
   * @brief A pointer to an object defining the structure of metadata classes
   * and enums. When this is not null, then `schemaUri` shall be undefined.
   */
  CesiumUtility::IntrusivePointer<CesiumGltf::Schema> pSchema;

  /**
   * @brief The URI (or IRI) of the external schema file. When this is defined,
   * then `schema` shall be nullptr.
   */
  std::optional<std::string> schemaUri;

  /**
   * @brief An object containing statistics about metadata entities.
   */
  std::optional<CesiumGltf::Statistics> statistics;

  /**
   * @brief An array of groups that tile content may belong to. Each element of
   * this array is a metadata entity that describes the group. The tile content
   * `group` property is an index into this array.
   */
  std::vector<CesiumTilesetJson::GroupMetadata> groups;

  /**
   * @brief A metadata entity that is associated with this tileset.
   */
  std::optional<CesiumGltf::ExtensionExtStructuralMetadata> metadata;

  /**
   * @brief The error, in meters, introduced if this tileset is not rendered. At
   * runtime, the geometric error is used to compute screen space error (SSE),
   * i.e., the error measured in pixels.
   */
  std::optional<double> geometricError;

  /**
   * @brief Names of 3D Tiles extensions used somewhere in this tileset.
   */
  std::vector<std::string> extensionsUsed;

  /**
   * @brief Names of 3D Tiles extensions required to properly load this tileset.
   * Each element of this array shall also be contained in `extensionsUsed`.
   */
  std::vector<std::string> extensionsRequired;

  /**
   * @brief Asynchronously loads the @ref schema from the @ref schemaUri.
   * If the @ref schemaUri does not contain a value, this method does
   * nothing and returns an already-resolved future.
   *
   * Calling this method multiple times will return the same shared future each
   * time, unless the @ref schemaUri is changed. In that case, when this
   * method is called, the previous load is canceled and the new one begins.
   *
   * @param asyncSystem The async system used to do work in threads.
   * @param pAssetAccessor The asset accessor used to request the schema from
   * the schemaUri.
   * @return A future that resolves when the schema has been loaded from the
   * schemaUri.
   */
  CesiumAsync::SharedFuture<void>& loadSchemaUri(
      const CesiumAsync::AsyncSystem& asyncSystem,
      const std::shared_ptr<CesiumAsync::IAssetAccessor>& pAssetAccessor);

private:
  std::optional<CesiumAsync::SharedFuture<void>> _loadingFuture;
  std::optional<std::string> _loadingSchemaUri;
  std::shared_ptr<bool> _pLoadingCanceled;
};

} // namespace Cesium3DTiles
