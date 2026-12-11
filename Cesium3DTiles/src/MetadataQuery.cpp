#include <Cesium3DTiles/MetadataQuery.h>
#include <CesiumGltf/Class.h>
#include <CesiumGltf/ClassProperty.h>
#include <CesiumGltf/ExtensionExtStructuralMetadata.h>
#include <CesiumGltf/Schema.h>
#include <CesiumTilesetJson/Class.h>
#include <CesiumTilesetJson/ClassProperty.h>
#include <CesiumTilesetJson/MetadataEntity.h>
#include <CesiumTilesetJson/Schema.h>

#include <optional>
#include <string>
#include <utility>

namespace Cesium3DTiles {

std::optional<FoundMetadataProperty>
MetadataQuery::findFirstPropertyWithSemantic(
    const CesiumGltf::Schema& schema,
    const CesiumGltf::ExtensionExtStructuralMetadata& entity,
    const std::string& semantic) {
  auto classIt = schema.classes.find(entity.classProperty);
  if (classIt == schema.classes.end()) {
    return std::nullopt;
  }

  const CesiumGltf::Class& klass = classIt->second;
  for (const auto& propertyValue : entity.properties) {
    auto propertyIt = klass.properties.find(propertyValue.first);
    if (propertyIt == klass.properties.end())
      continue;

    const CesiumGltf::ClassProperty& classProperty = propertyIt->second;
    if (classProperty.semantic == semantic) {
      return FoundMetadataProperty{
          classIt->first,
          classIt->second,
          propertyValue.first,
          propertyIt->second,
          propertyValue.second};
    }
  }

  return std::nullopt;
}

} // namespace Cesium3DTiles
