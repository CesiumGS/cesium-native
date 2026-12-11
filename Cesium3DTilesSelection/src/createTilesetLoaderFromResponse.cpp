#include "createTilesetLoaderFromResponse.h"

#include "LayerJsonTerrainLoader.h"
#include "TilesetGltfLoader.h"
#include "TilesetJsonLoader.h"

#include <Cesium3DTiles/FileFormat.h>
#include <Cesium3DTilesSelection/TilesetContentLoader.h>
#include <Cesium3DTilesSelection/TilesetContentLoaderResult.h>
#include <Cesium3DTilesSelection/TilesetContentOptions.h>
#include <CesiumAsync/AsyncSystem.h>
#include <CesiumAsync/Future.h>
#include <CesiumAsync/HttpHeaders.h>
#include <CesiumAsync/IAssetAccessor.h>
#include <CesiumAsync/IAssetRequest.h>
#include <CesiumAsync/IAssetResponse.h>
#include <CesiumGeospatial/Ellipsoid.h>
#include <CesiumGltfReader/GltfReader.h>

#include <fmt/format.h>
#include <rapidjson/document.h>
#include <spdlog/logger.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

using Cesium3DTiles::FileFormat;

namespace Cesium3DTilesSelection {

namespace {
CesiumAsync::Future<TilesetContentLoaderResult<TilesetContentLoader>>
createTilesetGltfLoader(
    CesiumGltfReader::GltfReaderResult&& gltfResult,
    const CesiumAsync::AsyncSystem& asyncSystem,
    const std::shared_ptr<CesiumAsync::IAssetAccessor>& pAssetAccessor,
    const std::shared_ptr<spdlog::logger>& pLogger,
    const std::string& url,
    const CesiumAsync::HttpHeaders& headers,
    const CesiumGeospatial::Ellipsoid& ellipsoid) {
  if (!gltfResult.model) {
    std::string error = "Errors while trying to read glTF: ";
    for (const std::string& e : gltfResult.errors) {
      error += "- " + e + "\n";
    }
    TilesetContentLoaderResult<TilesetContentLoader> result;
    result.errors.emplaceError(error);
    return asyncSystem.createResolvedFuture(std::move(result));
  }

  return TilesetGltfLoader::createLoader(
             asyncSystem,
             pAssetAccessor,
             pLogger,
             url,
             headers,
             std::move(*gltfResult.model),
             ellipsoid)
      .thenImmediately(
          [](TilesetContentLoaderResult<TilesetGltfLoader>&& result) {
            return TilesetContentLoaderResult<TilesetContentLoader>(
                std::move(result));
          });
}
} // namespace

CesiumAsync::Future<TilesetContentLoaderResult<TilesetContentLoader>>
createTilesetLoaderFromResponse(
    const CesiumAsync::AsyncSystem& asyncSystem,
    const std::shared_ptr<CesiumAsync::IAssetAccessor>& pAssetAccessor,
    const std::shared_ptr<spdlog::logger>& pLogger,
    const TilesetContentOptions& contentOptions,
    const std::shared_ptr<CesiumAsync::IAssetRequest>& pCompletedRequest,
    const CesiumGeospatial::Ellipsoid& ellipsoid,
    bool allowLayerJson,
    const UnsupportedFormatMessageCallback& unsupportedFormatMessage) {
  return asyncSystem.runInWorkerThread([=]() {
    const CesiumAsync::IAssetResponse* pResponse =
        pCompletedRequest->response();
    const std::string& url = pCompletedRequest->url();
    if (!pResponse) {
      TilesetContentLoaderResult<TilesetContentLoader> result;
      result.errors.emplaceError(
          fmt::format("Did not receive a valid response for tileset {}", url));
      return asyncSystem.createResolvedFuture(std::move(result));
    }

    uint16_t statusCode = pResponse->statusCode();
    if (statusCode != 0 && (statusCode < 200 || statusCode >= 300)) {
      TilesetContentLoaderResult<TilesetContentLoader> result;
      result.errors.emplaceError(fmt::format(
          "Received status code {} for tileset {}",
          statusCode,
          url));
      result.statusCode = statusCode;
      return asyncSystem.createResolvedFuture(std::move(result));
    }

    const std::span<const std::byte>& responseData = pResponse->data();

    // Determine what format this is in to apply the correct reader and loader.
    FileFormat::Type type = FileFormat::getBestFittingFormat(responseData);

    if (type == FileFormat::Type::GltfBinary) {
      CesiumGltfReader::GltfReader gltfReader;
      CesiumGltfReader::GltfReaderResult gltfResult = gltfReader.readGltf(
          responseData,
          contentOptions.toGltfReaderOptions());
      return createTilesetGltfLoader(
          std::move(gltfResult),
          asyncSystem,
          pAssetAccessor,
          pLogger,
          url,
          pCompletedRequest->headers(),
          ellipsoid);
    }

    // Fall back on JSON and find the best fitting type.
    rapidjson::Document json;
    json.Parse(
        reinterpret_cast<const char*>(responseData.data()),
        responseData.size());
    if (json.HasParseError()) {
      TilesetContentLoaderResult<TilesetContentLoader> result;
      result.errors.emplaceError(fmt::format(
          "Error when parsing tileset JSON, error code {} at byte offset {}",
          json.GetParseError(),
          json.GetErrorOffset()));
      return asyncSystem.createResolvedFuture(std::move(result));
    }

    type = FileFormat::getBestFittingFormat(json);

    if (type == FileFormat::Type::GltfJson) {
      CesiumGltfReader::GltfReader gltfReader;
      return gltfReader
          .readGltfAndExternalData(
              json,
              asyncSystem,
              pCompletedRequest->headers(),
              pAssetAccessor,
              url,
              contentOptions.toGltfReaderOptions())
          .thenInWorkerThread(
              [asyncSystem,
               pAssetAccessor,
               pLogger,
               url,
               headers = pCompletedRequest->headers(),
               ellipsoid](CesiumGltfReader::GltfReaderResult&& gltfResult) {
                return createTilesetGltfLoader(
                    std::move(gltfResult),
                    asyncSystem,
                    pAssetAccessor,
                    pLogger,
                    url,
                    headers,
                    ellipsoid);
              });
    }

    if (type == FileFormat::Type::TilesetJson) {
      return TilesetJsonLoader::createLoader(
                 asyncSystem,
                 pAssetAccessor,
                 pLogger,
                 url,
                 pCompletedRequest->headers(),
                 std::move(json),
                 ellipsoid)
          .thenImmediately(
              [](TilesetContentLoaderResult<TilesetJsonLoader>&& result) {
                return TilesetContentLoaderResult<TilesetContentLoader>(
                    std::move(result));
              });
    }

    if (allowLayerJson && type == FileFormat::Type::LayerJson) {
      const CesiumAsync::HttpHeaders& completedRequestHeaders =
          pCompletedRequest->headers();
      std::vector<CesiumAsync::IAssetAccessor::THeader> flatHeaders(
          completedRequestHeaders.begin(),
          completedRequestHeaders.end());
      return LayerJsonTerrainLoader::createLoader(
                 asyncSystem,
                 pAssetAccessor,
                 contentOptions,
                 url,
                 flatHeaders,
                 json,
                 ellipsoid)
          .thenImmediately(
              [](TilesetContentLoaderResult<LayerJsonTerrainLoader>&& result) {
                return TilesetContentLoaderResult<TilesetContentLoader>(
                    std::move(result));
              });
    }

    TilesetContentLoaderResult<TilesetContentLoader> result;
    result.errors.emplaceError(unsupportedFormatMessage(url, type));
    return asyncSystem.createResolvedFuture(std::move(result));
  });
}

} // namespace Cesium3DTilesSelection
