#pragma once

#include <Cesium3DTiles/Library.h>
#include <CesiumUtility/ExtensibleObject.h>

#include <optional>
#include <string>

namespace Cesium3DTiles {

/**
 * @brief Metadata about an entire tileset. Contains a union of properties from
 * 3D Tiles 1.0 to 2.0.
 */
struct CESIUM3DTILES_API Asset : public CesiumUtility::ExtensibleObject {
  /**
   * @brief The 3D Tiles version in the form of `<major>.<minor>`. The version
   * defines the JSON schema for the tileset JSON and the base set of tile
   * formats.
   */
  std::string version;

  /**
   * @brief Application-specific version of this tileset, e.g., for when an
   * existing tileset is updated.
   */
  std::optional<std::string> tilesetVersion;

  /**
   * @brief A copyright message suitable for display to credit the content
   * creator.
   */
  std::optional<std::string> copyright;

  /**
   * @brief Tool that generated this tileset. Useful for debugging.
   */
  std::optional<std::string> generator;
};

} // namespace Cesium3DTiles
