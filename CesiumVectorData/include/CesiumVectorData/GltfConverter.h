#pragma once

#include <CesiumGeospatial/Ellipsoid.h>
#include <CesiumGltf/Model.h>
#include <CesiumGltf/Schema.h>
#include <CesiumTilesetJsonReader/ExtensionSchemaMaxarContentGeoJsonReader.h>
#include <CesiumUtility/IntrusivePointer.h>
#include <CesiumUtility/Result.h>
#include <CesiumVectorData/GeoJsonDocument.h>

#include <rapidjson/document.h>

#include <optional>

namespace CesiumVectorData {

/**
 * @brief The result of converting a GeoJSON document to glTF.
 */
using ConverterResult = CesiumUtility::Result<CesiumGltf::Model>;

/**
 * @brief The result of converting a MAXAR_content_geojson schema to a glTF
 * schema.
 */
using ConvertSchemaResult =
    CesiumUtility::Result<CesiumUtility::IntrusivePointer<CesiumGltf::Schema>>;

/**
 * @brief Convert GeoJSON documents to glTF.
 */
class CESIUMVECTORDATA_API GltfConverter {
public:
  /**
   * @brief Convert geoJSON document to a result containing a glTF Model
   * object.
   *
   * @param geoJson The GeoJSON document.
   * @param ellipsoid The ellipsoid for GeoJSON coordinates.
   * @param pSchema the schema to use for converting GeoJSON feature properties
   * to glTF EXT_structural_metadata properties.
   * @returns A result object that includes the glTF Model and any errors.
   */
  static ConverterResult convert(
      const GeoJsonDocument& geoJson,
      const CesiumGeospatial::Ellipsoid& ellipsoid,
      const CesiumUtility::IntrusivePointer<CesiumGltf::Schema>& pSchema =
          nullptr);

  /**
   * @brief Convert MAXAR_content_geojson schema into a glTF schema.
   * @param maxarSchema The schema extension object supplied with a GeoJson
   * tileset
   * @returns A result object that includes the converted schema and any errors.
   */
  static ConvertSchemaResult convertSchema(
      const CesiumTilesetJson::ExtensionSchemaMaxarContentGeoJson& maxarSchema);

  /**
   * @brief Look for metadata specifying glTF models and their positions in a
   * Model's metadata, and instantiate them as glTF 2.1 external assets.
   * @param model a glTF Model.
   * @param ellipsoid The ellipsoid used by the model.
   * @param rootNodeIndex The node in the model that will be the parent of
   * models.
   * @param classKey The name of the metadata class containing reference model
   * data.
   */
  static ConverterResult createReferenceModels(
      CesiumGltf::Model&& model,
      const CesiumGeospatial::Ellipsoid& ellipsoid,
      int32_t rootNodeIndex,
      std::optional<std::string> classKey = std::nullopt);
};
} // namespace CesiumVectorData
