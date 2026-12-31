#pragma once

#include <CesiumUtility/Result.h>

namespace CesiumGltf {
struct Class;
struct ClassProperty;
struct ClassStatistics;
struct Enum;
struct EnumValue;
struct Layer;
struct PropertyStatistics;
struct Schema;
struct Statistics;
struct ExtensionExtStructuralMetadata;
} // namespace CesiumGltf

namespace CesiumTilesetJson {
struct Class;
struct ClassProperty;
struct ClassStatistics;
struct Enum;
struct EnumValue;
struct GroupMetadata;
struct PropertyStatistics;
struct Properties;
struct Schema;
struct Statistics;
struct MetadataEntity;
} // namespace CesiumTilesetJson

namespace Cesium3DTiles {

/**
 * @brief Supports conversion of metadata elements between 3D Tiles 1.1 and 3D
 * Tiles 2.0 (glTF 2.1).
 */
class MetadataInterop {
public:
  /**
   * @brief Converts a @ref CesiumTilesetJson::ClassProperty to a @ref
   * CesiumGltf::ClassProperty.
   *
   * @param classProperty The @ref CesiumTilesetJson::ClassProperty to convert.
   * @returns The converted class property.
   */
  static CesiumGltf::ClassProperty
  convertClassProperty(CesiumTilesetJson::ClassProperty&& classProperty);

  /**
   * @brief Converts a @ref CesiumGltf::ClassProperty to a @ref
   * CesiumTilesetJson::ClassProperty.
   *
   * @param classProperty The @ref CesiumGltf::ClassProperty to convert.
   * @returns The converted class property.
   */
  static CesiumTilesetJson::ClassProperty
  convertClassProperty(CesiumGltf::ClassProperty&& classProperty);

  /**
   * @brief Converts a @ref CesiumTilesetJson::Class to a @ref
   * CesiumGltf::Class.
   *
   * @param class_ The @ref CesiumTilesetJson::Class to convert.
   * @returns The converted class.
   */
  static CesiumGltf::Class convertClass(CesiumTilesetJson::Class&& class_);

  /**
   * @brief Converts a @ref CesiumGltf::Class to a @ref
   * CesiumTilesetJson::Class.
   *
   * @param class_ The @ref CesiumGltf::Class to convert.
   * @returns The converted class.
   */
  static CesiumTilesetJson::Class convertClass(CesiumGltf::Class&& class_);

  /**
   * @brief Converts a @ref CesiumTilesetJson::EnumValue to a @ref
   * CesiumGltf::EnumValue.
   *
   * @param enumValue The @ref CesiumTilesetJson::EnumValue to convert.
   * @returns The converted enum value.
   */
  static CesiumGltf::EnumValue
  convertEnumValue(CesiumTilesetJson::EnumValue&& enumValue);

  /**
   * @brief Converts a @ref CesiumGltf::EnumValue to a @ref
   * CesiumTilesetJson::EnumValue.
   *
   * @param enumValue The @ref CesiumGltf::EnumValue to convert.
   * @returns The converted enum value.
   */
  static CesiumTilesetJson::EnumValue
  convertEnumValue(CesiumGltf::EnumValue&& enumValue);

  /**
   * @brief Converts a @ref CesiumTilesetJson::Enum to a @ref
   * CesiumGltf::Enum.
   *
   * @param enum_ The @ref CesiumTilesetJson::Enum to convert.
   * @returns The converted enum.
   */
  static CesiumGltf::Enum convertEnum(CesiumTilesetJson::Enum&& enum_);

  /**
   * @brief Converts a @ref CesiumGltf::Enum to a @ref
   * CesiumTilesetJson::Enum.
   *
   * @param enum_ The @ref CesiumGltf::Enum to convert.
   * @returns The converted enum.
   */
  static CesiumTilesetJson::Enum convertEnum(CesiumGltf::Enum&& enum_);

  /**
   * @brief Converts a @ref CesiumTilesetJson::Schema to a @ref
   * CesiumGltf::Schema.
   *
   * @param schema The @ref CesiumTilesetJson::Schema to convert.
   * @returns The converted schema.
   */
  static CesiumGltf::Schema convertSchema(CesiumTilesetJson::Schema&& schema);

  /**
   * @brief Converts a @ref CesiumGltf::Schema to a @ref
   * CesiumTilesetJson::Schema.
   *
   * @param schema The @ref CesiumGltf::Schema to convert.
   * @returns The converted schema.
   */
  static CesiumTilesetJson::Schema convertSchema(CesiumGltf::Schema&& schema);

  /**
   * @brief Converts a @ref CesiumTilesetJson::PropertyStatistics to a @ref
   * CesiumGltf::PropertyStatistics.
   *
   * @param propertyStatistics The @ref CesiumTilesetJson::PropertyStatistics to
   * convert.
   * @returns The converted property statistics.
   */
  static CesiumGltf::PropertyStatistics convertPropertyStatistics(
      CesiumTilesetJson::PropertyStatistics&& propertyStatistics);

  /**
   * @brief Converts a @ref CesiumGltf::PropertyStatistics to a @ref
   * CesiumTilesetJson::PropertyStatistics.
   *
   * @param propertyStatistics The @ref CesiumGltf::PropertyStatistics to
   * convert.
   * @returns The converted property statistics.
   */
  static CesiumTilesetJson::PropertyStatistics convertPropertyStatistics(
      CesiumGltf::PropertyStatistics&& propertyStatistics);

  /**
   * @brief Converts a @ref CesiumTilesetJson::Properties to a @ref
   * CesiumGltf::PropertyStatistics.
   *
   * @param properties The @ref CesiumTilesetJson::Properties to convert.
   * @returns The converted properties.
   */
  static CesiumGltf::PropertyStatistics
  convertProperties(CesiumTilesetJson::Properties&& properties);

  /**
   * @brief Converts a @ref CesiumGltf::ClassStatistics to a @ref
   * CesiumTilesetJson::ClassStatistics.
   *
   * @param classStatistics The @ref CesiumGltf::ClassStatistics to convert.
   * @returns The converted class statistics.
   */
  static CesiumTilesetJson::ClassStatistics
  convertClassStatistics(CesiumGltf::ClassStatistics&& classStatistics);

  /**
   * @brief Converts a @ref CesiumTilesetJson::ClassStatistics to a @ref
   * CesiumGltf::ClassStatistics.
   *
   * @param classStatistics The @ref CesiumTilesetJson::ClassStatistics to
   * convert.
   * @returns The converted class statistics.
   */
  static CesiumGltf::ClassStatistics
  convertClassStatistics(CesiumTilesetJson::ClassStatistics&& classStatistics);

  /**
   * @brief Converts a dictionary of properties (from @ref
   * CesiumTilesetJson::Tileset::properties) to a @ref
   * CesiumGltf::ClassStatistics.
   *
   * @param properties The dictionary of properties to convert.
   * @returns The converted class statistics.
   */
  static CesiumGltf::ClassStatistics convertDictionaryOfProperties(
      std::unordered_map<std::string, CesiumTilesetJson::Properties>&&
          properties);

  /**
   * @brief Converts a @ref CesiumTilesetJson::Statistics to a @ref
   * CesiumGltf::Statistics.
   *
   * @param statistics The @ref CesiumTilesetJson::Statistics to convert.
   * @returns The converted statistics.
   */
  static CesiumGltf::Statistics
  convertStatistics(CesiumTilesetJson::Statistics&& statistics);

  /**
   * @brief Converts a @ref CesiumGltf::Statistics to a @ref
   * CesiumTilesetJson::Statistics.
   *
   * @param statistics The @ref CesiumGltf::Statistics to convert.
   * @returns The converted statistics.
   */
  static CesiumTilesetJson::Statistics
  convertStatistics(CesiumGltf::Statistics&& statistics);

  /**
   * @brief Converts a @ref
   * CesiumTilesetJson::MetadataEntity to a @ref
   * CesiumGltf::ExtensionExtStructuralMetadata.
   *
   * @param metadataEntity The @ref CesiumTilesetJson::MetadataEntity to
   * convert.
   * @returns The converted metadata entity.
   */
  static CesiumGltf::ExtensionExtStructuralMetadata
  convertMetadataEntity(CesiumTilesetJson::MetadataEntity&& metadataEntity);

  /**
   * @brief Converts a @ref CesiumGltf::ExtensionExtStructuralMetadata to a @ref
   * CesiumTilesetJson::MetadataEntity.
   *
   * @param extension The @ref CesiumGltf::ExtensionExtStructuralMetadata
   * to convert.
   * @returns The converted extension.
   */
  static CesiumTilesetJson::MetadataEntity
  convertExtensionExtStructuralMetadata(
      CesiumGltf::ExtensionExtStructuralMetadata&& extension);

  /**
   * @brief Converts a @ref CesiumTilesetJson::GroupMetadata to a @ref
   * CesiumGltf::Layer.
   *
   * @param groupMetadata The @ref CesiumTilesetJson::GroupMetadata to convert.
   * @param groupName The name of the group, used as the name of the layer.
   * @returns The group metadata converted to a layer.
   */
  static CesiumGltf::Layer convertGroupMetadata(
      CesiumTilesetJson::GroupMetadata&& groupMetadata,
      const std::string& groupName);

  /**
   * @brief Converts a @ref CesiumGltf::Layer to a @ref
   * CesiumTilesetJson::GroupMetadata.
   *
   * @param layer The @ref CesiumGltf::Layer to convert.
   * @returns The conversion result with potential warnings or errors.
   */
  static CesiumUtility::Result<CesiumTilesetJson::GroupMetadata>
  convertLayer(CesiumGltf::Layer&& layer);
};
} // namespace Cesium3DTiles
