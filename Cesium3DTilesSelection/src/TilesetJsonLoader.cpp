#include "TilesetJsonLoader.h"

#include "ExternalContentInitializer.h"
#include "ImplicitOctreeLoader.h"
#include "ImplicitQuadtreeLoader.h"
#include "logTileLoadResult.h"

#include <Cesium3DTiles/Asset.h>
#include <Cesium3DTiles/BoundingVolume.h>
#include <Cesium3DTiles/FileFormat.h>
#include <Cesium3DTiles/MetadataInterop.h>
#include <Cesium3DTiles/TileRefine.h>
#include <Cesium3DTiles/TilesetMetadata.h>
#include <Cesium3DTilesSelection/Tile.h>
#include <Cesium3DTilesSelection/TileContent.h>
#include <Cesium3DTilesSelection/TileID.h>
#include <Cesium3DTilesSelection/TileLoadResult.h>
#include <Cesium3DTilesSelection/TilesetContentLoader.h>
#include <Cesium3DTilesSelection/TilesetContentLoaderResult.h>
#include <Cesium3DTilesSelection/TilesetContentOptions.h>
#include <Cesium3DTilesSelection/TilesetExternals.h>
#include <CesiumAsync/AsyncSystem.h>
#include <CesiumAsync/HttpHeaders.h>
#include <CesiumAsync/IAssetAccessor.h>
#include <CesiumAsync/IAssetRequest.h>
#include <CesiumAsync/IAssetResponse.h>
#include <CesiumGeometry/Axis.h>
#include <CesiumGeospatial/Ellipsoid.h>
#include <CesiumGltf/ClassStatistics.h>
#include <CesiumGltf/Schema.h>
#include <CesiumGltf/Statistics.h>
#include <CesiumGltfConverters/GltfConverterResult.h>
#include <CesiumGltfConverters/GltfConverters.h>
#include <CesiumGltfReader/GltfReader.h>
#include <CesiumJsonReader/JsonReader.h>
#include <CesiumTilesetJson/ExtensionContent3dTilesContentVoxels.h>
#include <CesiumTilesetJson/ExtensionMetadataEntityMaxarContentGeoJson.h>
#include <CesiumTilesetJsonReader/BoundingVolumeReader.h>
#include <CesiumTilesetJsonReader/ContentReader.h>
#include <CesiumTilesetJsonReader/ExtensionContent3dTilesContentVoxelsReader.h>
#include <CesiumTilesetJsonReader/ExtensionSchemaMaxarContentGeoJsonReader.h>
#include <CesiumTilesetJsonReader/TilesetReader.h>
#include <CesiumUtility/Assert.h>
#include <CesiumUtility/ErrorList.h>
#include <CesiumUtility/IntrusivePointer.h>
#include <CesiumUtility/JsonHelpers.h>
#include <CesiumUtility/Result.h>
#include <CesiumUtility/Uri.h>
#include <CesiumVectorData/GeoJsonDocument.h>
#include <CesiumVectorData/GltfConverter.h>

#include <fmt/format.h>
#include <glm/common.hpp>
#include <glm/ext/matrix_double4x4.hpp>
#include <glm/ext/vector_double3.hpp>
#include <glm/geometric.hpp>
#include <glm/gtx/quaternion.hpp>
#include <rapidjson/document.h>
#include <rapidjson/rapidjson.h>
#include <spdlog/logger.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

using namespace Cesium3DTiles;
using namespace CesiumGltfConverters;
using namespace CesiumTilesetJson;
using namespace CesiumTilesetJsonReader;
using namespace CesiumUtility;

namespace Cesium3DTilesSelection {
namespace {
/**
 * @brief Obtains the up-axis that should be used for glTF content of the
 * tileset.
 *
 * If the given tileset JSON does not contain an `asset.gltfUpAxis` string
 * property, then the default value of CesiumGeometry::Axis::Y is returned.
 *
 * Otherwise, a warning is printed, saying that the `gltfUpAxis` property is
 * not strictly compliant to the 3D tiles standard, and the return value
 * will depend on the string value of this property, which may be "X", "Y", or
 * "Z", case-insensitively, causing CesiumGeometry::Axis::X,
 * CesiumGeometry::Axis::Y, or CesiumGeometry::Axis::Z to be returned,
 * respectively.
 *
 * @param tileset The tileset JSON
 * @return The up-axis to use for glTF content
 */
CesiumGeometry::Axis obtainGltfUpAxis(
    const rapidjson::Document& tileset,
    const std::shared_ptr<spdlog::logger>& pLogger) {
  const auto assetIt = tileset.FindMember("asset");
  if (assetIt == tileset.MemberEnd()) {
    return CesiumGeometry::Axis::Y;
  }
  const rapidjson::Value& assetJson = assetIt->value;
  const auto gltfUpAxisIt = assetJson.FindMember("gltfUpAxis");
  if (gltfUpAxisIt == assetJson.MemberEnd()) {
    return CesiumGeometry::Axis::Y;
  }

  // SPDLOG_LOGGER_WARN(
  //     pLogger,
  //     "The tileset contains a gltfUpAxis property. "
  //     "This property is not part of the specification. "
  //     "All glTF content should use the Y-axis as the up-axis.");

  const rapidjson::Value& gltfUpAxisJson = gltfUpAxisIt->value;
  auto gltfUpAxisString = std::string(gltfUpAxisJson.GetString());
  if (gltfUpAxisString == "X" || gltfUpAxisString == "x") {
    return CesiumGeometry::Axis::X;
  }
  if (gltfUpAxisString == "Y" || gltfUpAxisString == "y") {
    return CesiumGeometry::Axis::Y;
  }
  if (gltfUpAxisString == "Z" || gltfUpAxisString == "z") {
    return CesiumGeometry::Axis::Z;
  }

  SPDLOG_LOGGER_WARN(
      pLogger,
      "Unknown gltfUpAxis: {}, using default (Y)",
      gltfUpAxisString);
  return CesiumGeometry::Axis::Y;
}

std::optional<Cesium3DTiles::BoundingVolume> getBoundingVolumeProperty(
    const rapidjson::Value& tileJson,
    const std::string& key,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {
  const auto bvIt = tileJson.FindMember(key.c_str());
  if (bvIt == tileJson.MemberEnd() || !bvIt->value.IsObject()) {
    return std::nullopt;
  }

  CesiumTilesetJsonReader::BoundingVolumeReader reader;
  CesiumJsonReader::ReadJsonResult<CesiumTilesetJson::BoundingVolume>
      boundingVolumeResult = reader.readFromJson(bvIt->value);

  if (!boundingVolumeResult.value) {
    return std::nullopt;
  }

  const CesiumTilesetJson::BoundingVolume& result = *boundingVolumeResult.value;
  CesiumUtility::Result<Cesium3DTiles::BoundingVolume> parsedBoundingVolume =
      Cesium3DTiles::getBoundingVolume(result, ellipsoid);
  return parsedBoundingVolume.value;
}

using JsonFetcherResult = Result<rapidjson::Document>;

CesiumAsync::Future<JsonFetcherResult> getJson(
    const CesiumAsync::AsyncSystem& asyncSystem,
    const std::shared_ptr<CesiumAsync::IAssetAccessor>& pAssetAccessor,
    const std::string& jsonUrl,
    std::vector<CesiumAsync::IAssetAccessor::THeader>&& requestHeaders) {
  return pAssetAccessor->get(asyncSystem, jsonUrl, requestHeaders)
      .thenInWorkerThread(
          [](std::shared_ptr<CesiumAsync::IAssetRequest>&& pCompletedRequest) {
            auto pResponse = pCompletedRequest->response();
            const std::string& jsonUrl = pCompletedRequest->url();
            if (!pResponse) {
              ErrorList errors;
              errors.emplaceError(fmt::format(
                  "Did not receive a valid response for json {}",
                  jsonUrl));
              return JsonFetcherResult(errors);
            }
            uint16_t statusCode = pResponse->statusCode();
            if (statusCode != 0 && (statusCode < 200 || statusCode >= 300)) {
              ErrorList errors;
              errors.emplaceError(fmt::format(
                  "Received status code {} for tile content {}",
                  statusCode,
                  jsonUrl));
              return JsonFetcherResult(errors);
              ;
            }
            rapidjson::Document jsonContent;
            const auto& responseData = pResponse->data();
            jsonContent.Parse(
                reinterpret_cast<const char*>(responseData.data()),
                responseData.size());
            if (jsonContent.HasParseError()) {
              ErrorList errors;
              errors.emplaceError(fmt::format(
                  "Error when parsing JSON content, error code {} at byte "
                  "offset {}",
                  jsonContent.GetParseError(),
                  jsonContent.GetErrorOffset()));
              return JsonFetcherResult(errors);
            }
            return JsonFetcherResult(std::move(jsonContent));
          });
}

void createImplicitQuadtreeLoader(
    const char* contentUriTemplate,
    const char* subtreeUriTemplate,
    uint32_t subtreeLevels,
    uint32_t availableLevels,
    Tile& implicitTile,
    TilesetJsonLoader& currentLoader) {
  std::optional<ImplicitQuadtreeBoundingVolume> quadtreeBoundingVolume =
      getAsImplicitQuadtreeBoundingVolume(implicitTile.getBoundingVolume());
  if (!quadtreeBoundingVolume) {
    return;
  }

  auto pLoader = std::make_unique<ImplicitQuadtreeLoader>(
      currentLoader.getBaseUrl(),
      contentUriTemplate,
      subtreeUriTemplate,
      subtreeLevels,
      availableLevels,
      *quadtreeBoundingVolume,
      currentLoader.getUpAxis());

  TilesetContentLoader* pImplicitLoader = pLoader.get();
  currentLoader.addChildLoader(std::move(pLoader));

  // create an implicit root to associate with the above implicit loader
  std::vector<Tile> implicitRootTile;
  implicitRootTile.emplace_back(pImplicitLoader);
  implicitRootTile[0].setTransform(implicitTile.getTransform());
  implicitRootTile[0].setBoundingVolume(implicitTile.getBoundingVolume());
  implicitRootTile[0].setGeometricError(implicitTile.getGeometricError());
  implicitRootTile[0].setRefine(implicitTile.getRefine());
  implicitRootTile[0].setTileID(CesiumGeometry::QuadtreeTileID(0, 0, 0));
  implicitTile.createChildTiles(std::move(implicitRootTile));
}

void createImplicitOctreeLoader(
    const char* contentUriTemplate,
    const char* subtreeUriTemplate,
    uint32_t subtreeLevels,
    uint32_t availableLevels,
    Tile& implicitTile,
    TilesetJsonLoader& currentLoader) {
  std::optional<ImplicitOctreeBoundingVolume> octreeBoundingVolume =
      getAsImplicitOctreeBoundingVolume(implicitTile.getBoundingVolume());
  if (!octreeBoundingVolume) {
    return;
  }

  auto pLoader = std::make_unique<ImplicitOctreeLoader>(
      currentLoader.getBaseUrl(),
      contentUriTemplate,
      subtreeUriTemplate,
      subtreeLevels,
      availableLevels,
      *octreeBoundingVolume,
      currentLoader.getUpAxis());

  TilesetContentLoader* pImplicitLoader = pLoader.get();
  currentLoader.addChildLoader(std::move(pLoader));

  // create an implicit root to associate with the above implicit loader
  std::vector<Tile> implicitRootTile;
  implicitRootTile.emplace_back(pImplicitLoader);
  implicitRootTile[0].setTransform(implicitTile.getTransform());
  implicitRootTile[0].setBoundingVolume(implicitTile.getBoundingVolume());
  implicitRootTile[0].setGeometricError(implicitTile.getGeometricError());
  implicitRootTile[0].setRefine(implicitTile.getRefine());
  implicitRootTile[0].setTileID(CesiumGeometry::OctreeTileID(0, 0, 0, 0));
  implicitTile.createChildTiles(std::move(implicitRootTile));
}

void parseImplicitTileset(
    const rapidjson::Value& implicitExtensionJson,
    const char* contentUri,
    Tile& tile,
    TilesetJsonLoader& currentLoader) {
  auto implicitTiling = implicitExtensionJson.GetObject();
  auto tilingSchemeIt = implicitTiling.FindMember("subdivisionScheme");
  auto subtreeLevelsIt = implicitTiling.FindMember("subtreeLevels");
  auto subtreesIt = implicitTiling.FindMember("subtrees");
  auto availableLevelsIt = implicitTiling.FindMember("availableLevels");
  bool isMaximumLevel = false;
  if (availableLevelsIt == implicitTiling.MemberEnd()) {
    // old version of implicit uses maximumLevel instead of availableLevels.
    // They have similar semantics, except that "maximum" = index while
    // "available" = count
    availableLevelsIt = implicitTiling.FindMember("maximumLevel");
    isMaximumLevel = true;
  }

  // check that all the required properties above are available
  bool hasTilingSchemeProp = tilingSchemeIt != implicitTiling.MemberEnd() &&
                             tilingSchemeIt->value.IsString();
  bool hasSubtreeLevelsProp = subtreeLevelsIt != implicitTiling.MemberEnd() &&
                              subtreeLevelsIt->value.IsUint();
  bool hasAvailableLevelsProp =
      availableLevelsIt != implicitTiling.MemberEnd() &&
      availableLevelsIt->value.IsUint();
  bool hasSubtreesProp =
      subtreesIt != implicitTiling.MemberEnd() && subtreesIt->value.IsObject();
  if (!hasTilingSchemeProp || !hasSubtreeLevelsProp ||
      !hasAvailableLevelsProp || !hasSubtreesProp) {
    return;
  }

  auto subtrees = subtreesIt->value.GetObject();
  auto subtreesUriIt = subtrees.FindMember("uri");
  if (subtreesUriIt == subtrees.MemberEnd() ||
      !subtreesUriIt->value.IsString()) {
    return;
  }

  // create implicit loaders
  uint32_t subtreeLevels = subtreeLevelsIt->value.GetUint();
  uint32_t availableLevels =
      availableLevelsIt->value.GetUint() + uint32_t(isMaximumLevel);
  const char* subtreesUri = subtreesUriIt->value.GetString();
  const char* subdivisionScheme = tilingSchemeIt->value.GetString();

  if (std::strcmp(subdivisionScheme, "QUADTREE") == 0) {
    createImplicitQuadtreeLoader(
        contentUri,
        subtreesUri,
        subtreeLevels,
        availableLevels,
        tile,
        currentLoader);
  } else if (std::strcmp(subdivisionScheme, "OCTREE") == 0) {
    createImplicitOctreeLoader(
        contentUri,
        subtreesUri,
        subtreeLevels,
        availableLevels,
        tile,
        currentLoader);
  }
}

std::optional<Tile> parseTileJsonRecursively(
    const std::shared_ptr<spdlog::logger>& pLogger,
    const rapidjson::Value& tileJson,
    const glm::dmat4& parentTransform,
    Cesium3DTiles::TileRefine parentRefine,
    double parentGeometricError,
    TilesetJsonLoader& currentLoader,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {
  if (!tileJson.IsObject()) {
    return std::nullopt;
  }

  // parse tile transform
  const std::optional<glm::dmat4x4> transform =
      CesiumUtility::JsonHelpers::getTransformProperty(tileJson, "transform");
  glm::dmat4x4 tileTransform =
      parentTransform * transform.value_or(glm::dmat4x4(1.0));

  // parse bounding volume
  std::optional<Cesium3DTiles::BoundingVolume> boundingVolume =
      getBoundingVolumeProperty(tileJson, "boundingVolume", ellipsoid);
  if (!boundingVolume) {
    SPDLOG_LOGGER_ERROR(pLogger, "Tile did not contain a boundingVolume");
    return std::nullopt;
  }

  auto tileBoundingVolume = Cesium3DTiles::transformBoundingVolume(
      tileTransform,
      boundingVolume.value());

  // parse viewer request volume
  std::optional<Cesium3DTiles::BoundingVolume> tileViewerRequestVolume =
      getBoundingVolumeProperty(tileJson, "viewerRequestVolume", ellipsoid);
  if (tileViewerRequestVolume) {
    tileViewerRequestVolume = Cesium3DTiles::transformBoundingVolume(
        tileTransform,
        tileViewerRequestVolume.value());
  }

  // parse geometric error
  std::optional<double> geometricError =
      CesiumUtility::JsonHelpers::getScalarProperty(tileJson, "geometricError");
  if (!geometricError) {
    geometricError = parentGeometricError * 0.5;
    SPDLOG_LOGGER_WARN(
        pLogger,
        "Tile did not contain a geometricError. "
        "Using half of the parent tile's geometric error.");
  }

  const glm::dvec3 scale = glm::dvec3(
      glm::length(tileTransform[0]),
      glm::length(tileTransform[1]),
      glm::length(tileTransform[2]));
  const double maxScaleComponent =
      glm::max(scale.x, glm::max(scale.y, scale.z));
  double tileGeometricError = geometricError.value() * maxScaleComponent;

  // parse refinement
  Cesium3DTiles::TileRefine tileRefine = parentRefine;
  const auto refineIt = tileJson.FindMember("refine");
  if (refineIt != tileJson.MemberEnd() && refineIt->value.IsString()) {
    CesiumUtility::Result<Cesium3DTiles::TileRefine> parsedResult =
        Cesium3DTiles::getTileRefine(refineIt->value.GetString());
    if (parsedResult.value) {
      tileRefine = *parsedResult.value;
    } else {
      for (const std::string& error : parsedResult.errors.errors) {
        SPDLOG_LOGGER_WARN(pLogger, error);
      }
      SPDLOG_LOGGER_WARN(
          pLogger,
          "Found errors while parsing tile's refine value. The parent value "
          "will be used instead.");
    }
    for (const std::string& error : parsedResult.errors.warnings) {
      SPDLOG_LOGGER_WARN(pLogger, error);
    }
  }

  // Parse content member to determine tile content Url.
  const auto contentIt = tileJson.FindMember("content");
  bool hasContentMember =
      (contentIt != tileJson.MemberEnd()) && (contentIt->value.IsObject());

  std::optional<Content> maybeContent;
  if (hasContentMember) {
    ContentReader contentReader;
    auto contentResult = contentReader.readFromJson(contentIt->value);
    maybeContent = std::move(contentResult.value);
  }

  if (maybeContent && maybeContent->uri.empty()) {
    auto it = maybeContent->unknownProperties.find("url");
    if (it != maybeContent->unknownProperties.end()) {
      maybeContent->uri = it->second.getStringOrDefault({});
    }
  }

  const char* contentUri = maybeContent ? maybeContent->uri.c_str() : nullptr;
  std::optional<int64_t> group;
  if (maybeContent) {
    group = maybeContent->group;
  }

  // determine if tile has implicit tiling
  const rapidjson::Value* implicitTilingJson = nullptr;
  const auto implicitTilingIt = tileJson.FindMember("implicitTiling");
  if (implicitTilingIt != tileJson.MemberEnd() &&
      implicitTilingIt->value.IsObject()) {
    // this is an external tile pointing to an implicit tileset
    implicitTilingJson = &implicitTilingIt->value;
  } else {
    const auto extensionIt = tileJson.FindMember("extensions");
    if (extensionIt != tileJson.MemberEnd()) {
      // this is the legacy 3D Tiles Next implicit tiling extension
      const auto& extensions = extensionIt->value;
      const auto implicitExtensionIt =
          extensions.FindMember("3DTILES_implicit_tiling");
      if (implicitExtensionIt != extensions.MemberEnd() &&
          implicitExtensionIt->value.IsObject()) {
        implicitTilingJson = &implicitExtensionIt->value;
      }
    }
  }

  if (implicitTilingJson) {
    // Mark this tile as external.
    auto pExternalContent = std::make_unique<TileExternalContent>(true);

    // Check for 3DTILES_content_voxels, which is currently only supported for
    // implicitly tiled tilesets.
    if (maybeContent &&
        maybeContent->hasExtension<ExtensionContent3dTilesContentVoxels>()) {
      pExternalContent->extensions.emplace(
          ExtensionContent3dTilesContentVoxels::ExtensionName,
          std::move(maybeContent->extensions
                        [ExtensionContent3dTilesContentVoxels::ExtensionName]));
    }

    Tile tile{&currentLoader, TileID(), std::move(pExternalContent)};
    tile.setTransform(tileTransform);
    tile.setBoundingVolume(tileBoundingVolume);
    tile.setViewerRequestVolume(tileViewerRequestVolume);
    tile.setGeometricError(tileGeometricError);
    tile.setRefine(tileRefine);
    if (group) {
      tile.setGroup(*group);
    }

    parseImplicitTileset(*implicitTilingJson, contentUri, tile, currentLoader);

    return tile;
  }

  // this is a regular tile, then parse the content bounding volume
  std::optional<Cesium3DTiles::BoundingVolume> tileContentBoundingVolume;
  if (hasContentMember) {
    tileContentBoundingVolume = getBoundingVolumeProperty(
        contentIt->value,
        "boundingVolume",
        ellipsoid);
    if (tileContentBoundingVolume) {
      tileContentBoundingVolume = Cesium3DTiles::transformBoundingVolume(
          tileTransform,
          tileContentBoundingVolume.value());
    }
  }

  // parse tile's children
  std::vector<Tile> childTiles;
  const auto childrenIt = tileJson.FindMember("children");
  if (childrenIt != tileJson.MemberEnd() && childrenIt->value.IsArray()) {
    const auto& childrenJson = childrenIt->value;
    childTiles.reserve(childrenJson.Size());
    for (rapidjson::SizeType i = 0; i < childrenJson.Size(); ++i) {
      const auto& childJson = childrenJson[i];
      auto maybeChild = parseTileJsonRecursively(
          pLogger,
          childJson,
          tileTransform,
          tileRefine,
          tileGeometricError,
          currentLoader,
          ellipsoid);

      if (maybeChild) {
        childTiles.emplace_back(std::move(*maybeChild));
      }
    }
  }

  Tile tile{&currentLoader};
  tile.setTileID(contentUri ? contentUri : std::string{});
  tile.setTransform(tileTransform);
  tile.setBoundingVolume(tileBoundingVolume);
  tile.setViewerRequestVolume(tileViewerRequestVolume);
  tile.setGeometricError(tileGeometricError);
  tile.setRefine(tileRefine);
  tile.setContentBoundingVolume(tileContentBoundingVolume);
  if (group) {
    tile.setGroup(*group);
  }
  tile.createChildTiles(std::move(childTiles));

  return tile;
}

TilesetContentLoaderResult<TilesetJsonLoader> parseTilesetJson(
    const std::shared_ptr<spdlog::logger>& pLogger,
    const std::string& baseUrl,
    std::vector<CesiumAsync::IAssetAccessor::THeader>&& requestHeaders,
    const rapidjson::Document& tilesetJson,
    const glm::dmat4& parentTransform,
    Cesium3DTiles::TileRefine parentRefine,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {
  std::unique_ptr<Tile> pRootTile;
  auto gltfUpAxis = obtainGltfUpAxis(tilesetJson, pLogger);
  auto pLoader =
      std::make_unique<TilesetJsonLoader>(baseUrl, gltfUpAxis, ellipsoid);
  std::optional<ExtensionContent3dTilesContentVoxels> voxelExtension;

  const auto rootIt = tilesetJson.FindMember("root");
  if (rootIt != tilesetJson.MemberEnd()) {
    const rapidjson::Value& rootJson = rootIt->value;
    auto maybeRootTile = parseTileJsonRecursively(
        pLogger,
        rootJson,
        parentTransform,
        parentRefine,
        10000000.0,
        *pLoader,
        ellipsoid);

    if (maybeRootTile) {
      pRootTile = std::make_unique<Tile>(std::move(*maybeRootTile));
    }
  }

  return {
      std::move(pLoader),
      std::move(pRootTile),
      std::vector<LoaderCreditResult>{},
      std::move(requestHeaders),
      ErrorList{}};
}

CesiumUtility::ErrorList convertTilesetProperties(
    std::unordered_map<std::string, CesiumTilesetJson::Properties>& properties,
    Cesium3DTiles::TilesetMetadata& metadata) {
  if (!metadata.pSchema) {
    return CesiumUtility::ErrorList::error(
        "Could not upgrade 3D Tiles 1.0 properties because of the unresolved "
        "schema in the tileset metadata.");
  }

  // "properties" from 3D Tiles 1.0 are not defined by the schema / class
  // stucture introduced in 1.1, so manually look for a best-fitting
  // class. If one is not present, add it under a "default" class, which
  // is what BatchTableToGltfStructuralMetadata.cpp does.
  std::string_view bestFittingClass;

  size_t bestFittingClassPropertyCount = 0;
  for (auto& [className, classProperties] : metadata.pSchema->classes) {
    size_t propertyCount = 0;
    for (auto& [propertyName, property] : classProperties.properties) {
      if (properties.contains(propertyName)) {
        ++propertyCount;
      }
    }
    if (propertyCount > bestFittingClassPropertyCount) {
      bestFittingClassPropertyCount = propertyCount;
      bestFittingClass = className;
    }
  }

  if (bestFittingClass.empty()) {
    bestFittingClass = "default";
  }

  if (!metadata.statistics) {
    metadata.statistics.emplace();
  }

  CesiumUtility::ErrorList errors;

  std::unordered_map<std::string, CesiumGltf::ClassStatistics>& classes =
      metadata.statistics->classes;
  const std::string className(bestFittingClass);

  auto classIt = classes.find(className);
  if (classIt == classes.end()) {
    classes.emplace(
        className,
        MetadataInterop::convertDictionaryOfProperties(std::move(properties)));
    return errors;
  }

  // Statistics already exist for this class, so only fill in properties that
  // don't already have statistics.
  CesiumGltf::ClassStatistics& classStatistics = classIt->second;
  for (auto& [propertyName, property] : properties) {
    if (classStatistics.properties.contains(propertyName)) {
      errors.emplaceWarning(fmt::format(
          "Skipped upgrading 3D Tiles 1.0 property \"{}\" because statistics "
          "already exist for it in class \"{}\".",
          propertyName,
          className));
      continue;
    }

    classStatistics.properties.emplace(
        propertyName,
        MetadataInterop::convertProperties(std::move(property)));
  }

  return errors;
}

void removeRootPropertyAndParseTilesetMetadata(
    const std::shared_ptr<spdlog::logger>& pLogger,
    const std::string& baseUrl,
    rapidjson::Document&& tilesetJson,
    TileExternalContent& externalContent) {
  // Remove the root tile from the RapidJSON document. Parsing the complete tile
  // tree will take too long, and we don't need it.
  tilesetJson.RemoveMember("root");

  CesiumTilesetJsonReader::TilesetReader tilesetReader;
  auto tilesetResult = tilesetReader.readFromJson(tilesetJson);

  if (!tilesetResult.errors.empty() || !tilesetResult.warnings.empty()) {
    ErrorList errorList;
    errorList.warnings.resize(
        tilesetResult.errors.size() + tilesetResult.warnings.size());
    std::copy(
        std::make_move_iterator(tilesetResult.errors.begin()),
        std::make_move_iterator(tilesetResult.errors.end()),
        errorList.warnings.begin());
    std::copy(
        std::make_move_iterator(tilesetResult.warnings.begin()),
        std::make_move_iterator(tilesetResult.warnings.end()),
        errorList.warnings.begin() + std::vector<std::string>::difference_type(
                                         tilesetResult.errors.size()));
    errorList.logWarning(pLogger, "Could not parse metadata from tileset.json");
  }

  if (tilesetResult.value) {
    CesiumTilesetJson::Tileset& tileset = *tilesetResult.value;
    Cesium3DTiles::TilesetMetadata& metadata = externalContent.metadata;

    Cesium3DTiles::Asset& asset = metadata.asset;
    asset.version = std::move(tileset.asset.version);
    asset.tilesetVersion = std::move(tileset.asset.tilesetVersion);
    asset.extras = std::move(tileset.asset.extras);
    asset.unknownProperties = std::move(tileset.asset.unknownProperties);

    metadata.extensions = std::move(tileset.extensions);
    metadata.extensionsRequired = std::move(tileset.extensionsRequired);
    metadata.extensionsUsed = std::move(tileset.extensionsUsed);
    metadata.extras = std::move(tileset.extras);
    metadata.geometricError = tileset.geometricError;

    if (tileset.schema) {
      metadata.pSchema.emplace(
          MetadataInterop::convertSchema(std::move(*tileset.schema)));
    }
    if (tileset.schemaUri) {
      metadata.schemaUri =
          CesiumUtility::Uri::resolve(baseUrl, *tileset.schemaUri);
    }
    if (tileset.statistics) {
      metadata.statistics.emplace(
          MetadataInterop::convertStatistics(std::move(*tileset.statistics)));
    }
    if (tileset.metadata) {
      metadata.metadata.emplace(
          MetadataInterop::convertMetadataEntity(std::move(*tileset.metadata)));
    }

    if (!tileset.properties.empty()) {
      CesiumUtility::ErrorList errors =
          convertTilesetProperties(tileset.properties, metadata);
    }

    if (!tileset.groups.empty()) {
      metadata.layers.reserve(tileset.groups.size());
      for (size_t i = 0; i < tileset.groups.size(); ++i) {
        CesiumTilesetJson::GroupMetadata& groupMetadata = tileset.groups[i];
        std::string groupName = fmt::format("group {}", i);
        if (groupMetadata.extras.contains("name")) {
          groupName =
              groupMetadata.extras["name"].getStringOrDefault(groupName);
        }

        metadata.layers.emplace_back(MetadataInterop::convertGroupMetadata(
            std::move(groupMetadata),
            groupName));
      }
    }

    metadata.unknownProperties = std::move(tileset.unknownProperties);
  }
}

TileLoadResult parseExternalTilesetInWorkerThread(
    const glm::dmat4& tileTransform,
    CesiumGeometry::Axis upAxis,
    Cesium3DTiles::TileRefine tileRefine,
    const std::shared_ptr<spdlog::logger>& pLogger,
    const std::shared_ptr<CesiumAsync::IAssetAccessor>& pAssetAccessor,
    std::shared_ptr<CesiumAsync::IAssetRequest>&& pCompletedRequest,
    ExternalContentInitializer<TilesetJsonLoader>&& externalContentInitializer,
    const CesiumGeospatial::Ellipsoid& ellipsoid,
    rapidjson::Document&& tilesetJson) {
  const auto& tileUrl = pCompletedRequest->url();

  // Save the parsed external tileset into custom data.
  // We will propagate it back to tile later in the main
  // thread
  TilesetContentLoaderResult<TilesetJsonLoader> externalTilesetLoader =
      parseTilesetJson(
          pLogger,
          tileUrl,
          {pCompletedRequest->headers().begin(),
           pCompletedRequest->headers().end()},
          tilesetJson,
          tileTransform,
          tileRefine,
          ellipsoid);

  // Populate the root tile with metadata
  removeRootPropertyAndParseTilesetMetadata(
      pLogger,
      tileUrl,
      std::move(tilesetJson),
      externalContentInitializer.externalContent);

  // check and log any errors
  const auto& errors = externalTilesetLoader.errors;
  if (errors) {
    logTileLoadResult(pLogger, tileUrl, errors);

    // since the json cannot be parsed, we don't know the content of this tile
    return TileLoadResult::createFailedResult(
        pAssetAccessor,
        std::move(pCompletedRequest));
  }

  externalContentInitializer.pExternalTilesetLoaders =
      std::make_shared<TilesetContentLoaderResult<TilesetJsonLoader>>(
          std::move(externalTilesetLoader));

  // mark this tile has external content
  return TileLoadResult{
      TileExternalContent{},
      upAxis,
      std::nullopt,
      std::nullopt,
      std::nullopt,
      pAssetAccessor,
      std::move(pCompletedRequest),
      std::move(externalContentInitializer),
      TileLoadResultState::Success,
      ellipsoid};
}

TileLoadResult parseJsonContentInWorkerThread(
    const glm::dmat4& tileTransform,
    CesiumGeometry::Axis upAxis,
    Cesium3DTiles::TileRefine tileRefine,
    const std::shared_ptr<spdlog::logger>& pLogger,
    const std::shared_ptr<CesiumAsync::IAssetAccessor>& pAssetAccessor,
    std::shared_ptr<CesiumAsync::IAssetRequest>&& pCompletedRequest,
    ExternalContentInitializer<TilesetJsonLoader>&& externalContentInitializer,
    const CesiumGeospatial::Ellipsoid& ellipsoid,
    const IntrusivePointer<CesiumGltf::Schema>& pExternalSchema) {
  const CesiumAsync::IAssetResponse* pResponse = pCompletedRequest->response();
  const auto& responseData = pResponse->data();

  rapidjson::Document jsonContent;
  jsonContent.Parse(
      reinterpret_cast<const char*>(responseData.data()),
      responseData.size());
  if (jsonContent.HasParseError()) {
    SPDLOG_LOGGER_ERROR(
        pLogger,
        "Error when parsing JSON content, error code {} at byte offset {}",
        jsonContent.GetParseError(),
        jsonContent.GetErrorOffset());
    return TileLoadResult::createFailedResult(
        pAssetAccessor,
        std::move(pCompletedRequest));
  }

  auto format = FileFormat::getBestFittingFormat(jsonContent);

  if (format == FileFormat::Type::GeoJson) {
    auto geoJson = CesiumVectorData::GeoJsonDocument::fromGeoJson(jsonContent);
    if (!geoJson.value || geoJson.errors.hasErrors()) {
      SPDLOG_LOGGER_ERROR(pLogger, "Error parsing GeoJson document");
      return TileLoadResult::createFailedResult(
          pAssetAccessor,
          std::move(pCompletedRequest));
    }

    CesiumVectorData::ConverterResult converterResult =
        CesiumVectorData::GltfConverter::convert(
            *geoJson.value,
            ellipsoid,
            pExternalSchema);
    if (converterResult.value && !converterResult.errors.hasErrors()) {
      return TileLoadResult{
          std::move(*converterResult.value),
          CesiumGeometry::Axis::Y,
          std::nullopt,
          std::nullopt,
          std::nullopt,
          pAssetAccessor,
          std::move(pCompletedRequest),
          {},
          TileLoadResultState::Success,
          ellipsoid};
    }
    SPDLOG_LOGGER_ERROR(pLogger, "Error converting GeoJson to glTF");
    return TileLoadResult::createFailedResult(
        pAssetAccessor,
        std::move(pCompletedRequest));
  }

  return parseExternalTilesetInWorkerThread(
      tileTransform,
      upAxis,
      tileRefine,
      pLogger,
      pAssetAccessor,
      std::move(pCompletedRequest),
      std::move(externalContentInitializer),
      ellipsoid,
      std::move(jsonContent));
}
} // namespace

TilesetJsonLoader::TilesetJsonLoader(
    const std::string& baseUrl,
    CesiumGeometry::Axis upAxis,
    const CesiumGeospatial::Ellipsoid& ellipsoid)
    : _baseUrl{baseUrl}, _ellipsoid{ellipsoid}, _upAxis{upAxis}, _children{} {}

CesiumAsync::Future<TilesetContentLoaderResult<TilesetJsonLoader>>
TilesetJsonLoader::createLoader(
    const TilesetExternals& externals,
    const std::string& tilesetJsonUrl,
    const std::vector<CesiumAsync::IAssetAccessor::THeader>& requestHeaders,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {

  return externals.pAssetAccessor
      ->get(externals.asyncSystem, tilesetJsonUrl, requestHeaders)
      .thenInWorkerThread([ellipsoid,
                           asyncSystem = externals.asyncSystem,
                           pAssetAccessor = externals.pAssetAccessor,
                           pLogger = externals.pLogger](
                              const std::shared_ptr<CesiumAsync::IAssetRequest>&
                                  pCompletedRequest) {
        const CesiumAsync::IAssetResponse* pResponse =
            pCompletedRequest->response();
        const std::string& tileUrl = pCompletedRequest->url();
        if (!pResponse) {
          TilesetContentLoaderResult<TilesetJsonLoader> result;
          result.errors.emplaceError(fmt::format(
              "Did not receive a valid response for tile content {}",
              tileUrl));
          return asyncSystem.createResolvedFuture(std::move(result));
        }

        uint16_t statusCode = pResponse->statusCode();
        if (statusCode != 0 && (statusCode < 200 || statusCode >= 300)) {
          TilesetContentLoaderResult<TilesetJsonLoader> result;
          result.errors.emplaceError(fmt::format(
              "Received status code {} for tile content {}",
              statusCode,
              tileUrl));
          result.statusCode = statusCode;
          return asyncSystem.createResolvedFuture(std::move(result));
        }

        std::span<const std::byte> data = pResponse->data();

        rapidjson::Document tilesetJson;
        tilesetJson.Parse(
            reinterpret_cast<const char*>(data.data()),
            data.size());
        if (tilesetJson.HasParseError()) {
          TilesetContentLoaderResult<TilesetJsonLoader> result;
          result.errors.emplaceError(fmt::format(
              "Error when parsing tileset JSON, error code {} at byte offset "
              "{}",
              tilesetJson.GetParseError(),
              tilesetJson.GetErrorOffset()));
          return asyncSystem.createResolvedFuture(std::move(result));
        }

        return TilesetJsonLoader::createLoader(
            asyncSystem,
            pAssetAccessor,
            pLogger,
            pCompletedRequest->url(),
            pCompletedRequest->headers(),
            std::move(tilesetJson),
            ellipsoid);
      });
}

CesiumAsync::Future<TilesetContentLoaderResult<TilesetJsonLoader>>
TilesetJsonLoader::createLoader(
    const CesiumAsync::AsyncSystem& asyncSystem,
    const std::shared_ptr<CesiumAsync::IAssetAccessor>& pAssetAccessor,
    const std::shared_ptr<spdlog::logger>& pLogger,
    const std::string& tilesetJsonUrl,
    const CesiumAsync::HttpHeaders& requestHeaders,
    rapidjson::Document&& tilesetJson,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {
  TilesetContentLoaderResult<TilesetJsonLoader> result = parseTilesetJson(
      pLogger,
      tilesetJsonUrl,
      {requestHeaders.begin(), requestHeaders.end()},
      tilesetJson,
      glm::dmat4(1.0),
      Cesium3DTiles::TileRefine::Replace,
      ellipsoid);

  if (!result.pRootTile) {
    return asyncSystem.createResolvedFuture(std::move(result));
  }

  // A new root tile will be created to represent the tileset.json itself.
  // If the original root tile had 3DTILES_content_voxels, extract it here
  // so it can be transferred to the new root tile.
  std::optional<ExtensionContent3dTilesContentVoxels> maybeVoxelExtension;
  if (result.pRootTile->isExternalContent()) {
    Cesium3DTilesSelection::TileExternalContent* pExternalContent =
        result.pRootTile->getContent().getExternalContent();
    CESIUM_ASSERT(pExternalContent);

    auto* pVoxelExtension =
        pExternalContent->getExtension<ExtensionContent3dTilesContentVoxels>();
    if (pVoxelExtension) {
      maybeVoxelExtension = std::move(*pVoxelExtension);
      pExternalContent->removeExtension<ExtensionContent3dTilesContentVoxels>();
    }
  }

  std::vector<Tile> children;
  children.emplace_back(std::move(*result.pRootTile));

  auto pContent = std::make_unique<TileExternalContent>();
  if (maybeVoxelExtension) {
    pContent->extensions.emplace(
        CesiumTilesetJson::ExtensionContent3dTilesContentVoxels::ExtensionName,
        std::move(*maybeVoxelExtension));
  }

  result.pRootTile = std::make_unique<Tile>(
      children[0].getLoader(),
      TileID(),
      std::move(pContent));

  result.pRootTile->setTransform(children[0].getTransform());
  result.pRootTile->setBoundingVolume(children[0].getBoundingVolume());
  result.pRootTile->setUnconditionallyRefine();
  result.pRootTile->setRefine(children[0].getRefine());
  result.pRootTile->createChildTiles(std::move(children));

  // Populate the root tile with metadata
  TileExternalContent* pExternal =
      result.pRootTile->getContent().getExternalContent();
  CESIUM_ASSERT(pExternal);
  std::string externalSchemaUrl;
  if (pExternal) {
    removeRootPropertyAndParseTilesetMetadata(
        pLogger,
        tilesetJsonUrl,
        std::move(tilesetJson),
        *pExternal);
    if (pExternal->metadata.metadata) {
      auto* pMaxarGeoJsonExtension =
          pExternal->metadata.metadata
              ->getExtension<ExtensionMetadataEntityMaxarContentGeoJson>();
      if (pMaxarGeoJsonExtension &&
          pMaxarGeoJsonExtension->propertiesSchemaUri) {
        externalSchemaUrl = CesiumUtility::Uri::resolve(
            tilesetJsonUrl,
            *pMaxarGeoJsonExtension->propertiesSchemaUri);
      }
    }
  }
  std::vector<CesiumAsync::IAssetAccessor::THeader> requestHeaderVector(
      requestHeaders.begin(),
      requestHeaders.end());
  return asyncSystem.createResolvedFuture(std::move(result))
      .thenInWorkerThread([asyncSystem, pAssetAccessor](
                              TilesetContentLoaderResult<TilesetJsonLoader>&&
                                  result) {
        TileExternalContent* pExternal =
            result.pRootTile->getContent().getExternalContent();
        CESIUM_ASSERT(pExternal);

        if (!pExternal->hasExtension<ExtensionContent3dTilesContentVoxels>()) {
          return asyncSystem.createResolvedFuture(std::move(result));
        }

        // 3DTILES_content_voxels requires the tileset's schema to be loaded.
        TilesetMetadata& metadata = pExternal->metadata;
        if (!metadata.schemaUri) {
          // No schema URI, so this is ready to go.
          return asyncSystem.createResolvedFuture(std::move(result));
        }

        // Otherwise, prompt the schema to load from URI.
        return metadata.loadSchemaUri(asyncSystem, pAssetAccessor)
            .thenImmediately([result = std::move(result)]() mutable {
              return std::move(result);
            });
      })
      .thenInWorkerThread(
          [asyncSystem,
           pAssetAccessor,
           externalSchemaUrl,
           requestHeaders = std::move(requestHeaderVector),
           pLogger](
              TilesetContentLoaderResult<TilesetJsonLoader>&& result) mutable {
            if (!externalSchemaUrl.empty()) {
              return getJson(
                         asyncSystem,
                         pAssetAccessor,
                         externalSchemaUrl,
                         std::move(requestHeaders))
                  .thenInWorkerThread(
                      [result = std::move(result),
                       pLogger](JsonFetcherResult&& jsonResult) mutable {
                        if (jsonResult.value) {
                          CesiumTilesetJsonReader::
                              ExtensionSchemaMaxarContentGeoJsonReader
                                  maxarSchemaReader;
                          auto schemaReadResult =
                              maxarSchemaReader.readFromJson(*jsonResult.value);
                          if (!schemaReadResult.value ||
                              !schemaReadResult.errors.empty()) {
                            SPDLOG_LOGGER_ERROR(
                                pLogger,
                                "Error reading GeoJSON schema");
                          } else {
                            CesiumVectorData::ConvertSchemaResult schemaResult =
                                CesiumVectorData::GltfConverter::convertSchema(
                                    *schemaReadResult.value);
                            if (schemaResult.pValue) {
                              result.pLoader->_pExternalSchema =
                                  schemaResult.pValue;
                            } else {
                              SPDLOG_LOGGER_ERROR(
                                  pLogger,
                                  "Error converting GeoJSON schema");
                            }
                          }
                        }
                        return std::move(result);
                      });
            }
            return asyncSystem.createResolvedFuture(std::move(result));
          });
}

CesiumAsync::Future<TileLoadResult>
TilesetJsonLoader::loadTileContent(const TileLoadInput& loadInput) {
  const Tile& tile = loadInput.tile;
  // check if this tile belongs to a child loader
  auto currentLoader = tile.getLoader();
  if (currentLoader != this) {
    return currentLoader->loadTileContent(loadInput);
  }

  // this loader only handles Url ID
  const std::string* url = std::get_if<std::string>(&tile.getTileID());
  if (!url) {
    return loadInput.asyncSystem.createResolvedFuture<TileLoadResult>(
        TileLoadResult::createFailedResult(loadInput.pAssetAccessor, nullptr));
  }

  const glm::dmat4& tileTransform = tile.getTransform();
  Cesium3DTiles::TileRefine tileRefine = tile.getRefine();

  ExternalContentInitializer<TilesetJsonLoader> externalContentInitializer{
      nullptr,
      this,
      {}};

  const auto& ellipsoid = this->_ellipsoid;
  const auto& asyncSystem = loadInput.asyncSystem;
  const auto& pAssetAccessor = loadInput.pAssetAccessor;
  const auto& pLogger = loadInput.pLogger;
  const auto& pSharedAssetSystem = loadInput.pSharedAssetSystem;
  const auto& requestHeaders = loadInput.requestHeaders;
  const auto& contentOptions = loadInput.contentOptions;
  const auto& pExternalSchema = this->_pExternalSchema;

  // If the URL is empty, this tile is empty content and we don't need to make a
  // web request to complete the loading process (in fact, a web request would
  // produce incorrect results as it would just be a request for _baseUrl).
  if (url->empty()) {
    return loadInput.asyncSystem.createResolvedFuture<TileLoadResult>(
        TileLoadResult{
            TileEmptyContent{},
            this->_upAxis,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            pAssetAccessor,
            nullptr,
            {},
            TileLoadResultState::Success,
            ellipsoid});
  }

  std::string resolvedUrl =
      CesiumUtility::Uri::resolve(this->_baseUrl, *url, true);
  return pAssetAccessor->get(asyncSystem, resolvedUrl, requestHeaders)
      .thenInWorkerThread(
          [pLogger,
           contentOptions,
           tileTransform,
           tileRefine,
           ellipsoid,
           upAxis = _upAxis,
           externalContentInitializer = std::move(externalContentInitializer),
           pAssetAccessor,
           asyncSystem,
           pSharedAssetSystem,
           requestHeaders,
           pExternalSchema](std::shared_ptr<CesiumAsync::IAssetRequest>&&
                                pCompletedRequest) mutable {
            auto pResponse = pCompletedRequest->response();
            const std::string& tileUrl = pCompletedRequest->url();
            if (!pResponse) {
              SPDLOG_LOGGER_ERROR(
                  pLogger,
                  "Did not receive a valid response for tile content {}",
                  tileUrl);
              return asyncSystem.createResolvedFuture(
                  TileLoadResult::createFailedResult(
                      pAssetAccessor,
                      std::move(pCompletedRequest)));
            }

            uint16_t statusCode = pResponse->statusCode();
            if (statusCode != 0 && (statusCode < 200 || statusCode >= 300)) {
              SPDLOG_LOGGER_ERROR(
                  pLogger,
                  "Received status code {} for tile content {}",
                  statusCode,
                  tileUrl);
              return asyncSystem.createResolvedFuture(
                  TileLoadResult::createFailedResult(
                      pAssetAccessor,
                      std::move(pCompletedRequest)));
            }

            // find gltf converter
            const auto& responseData = pResponse->data();
            auto converter = GltfConverters::getConverterByMagic(responseData);
            if (!converter) {
              converter = GltfConverters::getConverterByFileExtension(tileUrl);
            }

            if (converter) {
              // Convert to gltf
              AssetFetcher assetFetcher{
                  asyncSystem,
                  pAssetAccessor,
                  tileUrl,
                  tileTransform,
                  requestHeaders,
                  upAxis};
              CesiumGltfReader::GltfReaderOptions gltfOptions =
                  contentOptions.toGltfReaderOptions();
              if (pSharedAssetSystem) {
                gltfOptions.pSharedAssetSystem = pSharedAssetSystem;
              }
              return converter(responseData, gltfOptions, assetFetcher)
                  .thenImmediately(
                      [ellipsoid,
                       pLogger,
                       upAxis,
                       tileUrl,
                       pAssetAccessor,
                       pCompletedRequest = std::move(pCompletedRequest)](
                          GltfConverterResult&& result) mutable {
                        logTileLoadResult(pLogger, tileUrl, result.errors);
                        if (result.errors || !result.model) {
                          return TileLoadResult::createFailedResult(
                              pAssetAccessor,
                              std::move(pCompletedRequest));
                        }
                        return TileLoadResult{
                            std::move(*result.model),
                            upAxis,
                            std::nullopt,
                            std::nullopt,
                            std::nullopt,
                            pAssetAccessor,
                            std::move(pCompletedRequest),
                            {},
                            TileLoadResultState::Success,
                            ellipsoid};
                      });
            } else {
              // Not renderable content, then it must be external tileset or
              // GeoJSON.
              return asyncSystem.createResolvedFuture(
                  parseJsonContentInWorkerThread(
                      tileTransform,
                      upAxis,
                      tileRefine,
                      pLogger,
                      pAssetAccessor,
                      std::move(pCompletedRequest),
                      std::move(externalContentInitializer),
                      ellipsoid,
                      pExternalSchema));
            }
          });
}

TileChildrenResult TilesetJsonLoader::createTileChildren(
    const Tile& tile,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {
  auto pLoader = tile.getLoader();
  if (pLoader != this) {
    return pLoader->createTileChildren(tile, ellipsoid);
  }

  return {{}, TileLoadResultState::Failed};
}

const std::string& TilesetJsonLoader::getBaseUrl() const noexcept {
  return this->_baseUrl;
}

CesiumGeometry::Axis TilesetJsonLoader::getUpAxis() const noexcept {
  return _upAxis;
}

const CesiumUtility::IntrusivePointer<CesiumGltf::Schema>&
TilesetJsonLoader::getExternalSchema() const noexcept {
  return _pExternalSchema;
}

void TilesetJsonLoader::addChildLoader(
    std::unique_ptr<TilesetContentLoader> pLoader) {
  if (this->getOwner() != nullptr) {
    pLoader->setOwner(*this->getOwner());
  }
  pLoader->setExternalSchema(this->_pExternalSchema.get());
  this->_children.emplace_back(std::move(pLoader));
}

void TilesetJsonLoader::setOwnerOfNestedLoaders(
    TilesetContentManager& owner) noexcept {
  for (const std::unique_ptr<TilesetContentLoader>& pLoader : this->_children) {
    pLoader->setOwner(owner);
  }
}

void TilesetJsonLoader::setExternalSchema(CesiumGltf::Schema* schema) {
  this->_pExternalSchema = schema;
}

CesiumUtility::IntrusivePointer<CesiumGltf::Schema>
TilesetJsonLoader::getExternalSchema() {
  return this->_pExternalSchema;
}
} // namespace Cesium3DTilesSelection
