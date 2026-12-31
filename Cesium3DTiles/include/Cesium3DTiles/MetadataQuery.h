#pragma once

#include <Cesium3DTiles/Library.h>
#include <CesiumUtility/JsonValue.h>

#include <string>
#include <unordered_map>

namespace CesiumGltf {
struct Class;
struct ClassProperty;
struct ExtensionExtStructuralMetadata;
struct Schema;
} // namespace CesiumGltf

namespace CesiumTilesetJson {
struct Schema;
struct MetadataEntity;
} // namespace CesiumTilesetJson

namespace Cesium3DTiles {

/**
 * @brief Holds the details of a found property in a @ref
 * CesiumGltf::ExtensionExtStructuralMetadata.
 *
 * Because this structure holds _references_ to the original @ref
 * CesiumGltf::Schema and
 * @ref CesiumGltf::ExtensionExtStructuralMetadata instances, it will be
 * invalidated if either are destroyed or modified. Continuing to access this
 * result in that scenario will result in undefined behavior.
 */
struct CESIUM3DTILES_API FoundMetadataProperty {
  /**
   * @brief A reference to the identifier of the class that contains the found
   * property within the @ref CesiumGltf::Schema.
   */
  const std::string& classIdentifier;

  /**
   * @brief A reference to the @ref CesiumGltf::Class that contains the found
   * property within the @ref CesiumGltf::Schema.
   */
  const CesiumGltf::Class& classDefinition;

  /**
   * @brief A reference to the identifier of the found property within the
   * @ref CesiumGltf::Schema.
   */
  const std::string& propertyIdentifier;

  /**
   * @brief A reference to the @ref CesiumGltf::ClassProperty describing the
   * found property within the @ref CesiumGltf::Schema.
   */
  const CesiumGltf::ClassProperty& propertyDefinition;

  /**
   * @brief A reference to the value of the found property within the
   * @ref CesiumGltf::ExtensionExtStructuralMetadata.
   */
  const CesiumUtility::JsonValue& propertyValue;
};

/**
 * @brief Convenience functions for querying metadata entity instances.
 */
class CESIUM3DTILES_API MetadataQuery {
public:
  /**
   * @brief Gets the first property with a given @ref
   * CesiumGltf::ClassProperty::semantic.
   *
   * @param schema The schema to use to look up semantics.
   * @param entity The metadata entity to search for a property with the
   * semantic.
   * @param semantic The semantic to find.
   * @return The details of the found property, or `std::nullopt` if a property
   * with the given semantic does not exist.
   */
  static std::optional<FoundMetadataProperty> findFirstPropertyWithSemantic(
      const CesiumGltf::Schema& schema,
      const CesiumGltf::ExtensionExtStructuralMetadata& entity,
      const std::string& semantic);
};

} // namespace Cesium3DTiles
