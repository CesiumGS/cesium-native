#pragma once

#include <Cesium3DTiles/FileFormat.h>
#include <Cesium3DTilesSelection/TilesetContentLoader.h>
#include <Cesium3DTilesSelection/TilesetContentLoaderResult.h>
#include <Cesium3DTilesSelection/TilesetContentOptions.h>
#include <CesiumAsync/AsyncSystem.h>
#include <CesiumAsync/Future.h>
#include <CesiumAsync/IAssetAccessor.h>
#include <CesiumAsync/IAssetRequest.h>
#include <CesiumGeospatial/Ellipsoid.h>

#include <spdlog/fwd.h>

#include <functional>
#include <memory>
#include <string>

namespace Cesium3DTilesSelection {

/**
 * @brief A callback that produces the error message reported when the response
 * is valid but not in a format supported by the caller.
 *
 * Receives the URL of the request and the detected format of the response.
 */
using UnsupportedFormatMessageCallback = std::function<
    std::string(const std::string& url, Cesium3DTiles::FileFormat::Type type)>;

/**
 * @brief Creates a @ref TilesetContentLoader for the content in a completed
 * request, provided that the content is a supported 3D Tiles type. The loader
 * creation may result in additional requests, e.g., to fetch external data.
 *
 * This function will always run on a worker thread, due to the heavy work
 * necessary to parse the underlying tileset.
 *
 * @param asyncSystem The async system.
 * @param pAssetAccessor The asset accessor used for any subsequent requests.
 * @param pLogger The logger.
 * @param contentOptions The tileset content options.
 * @param pCompletedRequest The completed request.
 * @param ellipsoid The ellipsoid of the tileset.
 * @param allowLayerJson Whether to accept and create a loader for a layer.json
 * response.
 * @param unsupportedFormatMessage Builds the error message when the response
 * format is not supported.
 *
 * @returns A future that resolves to a @ref TilesetContentLoaderResult with the
 * resulting loader. If the request failed or returned a non-success status
 * code, the result contains an error and the response's status code.
 */
CesiumAsync::Future<TilesetContentLoaderResult<TilesetContentLoader>>
createTilesetLoaderFromResponse(
    const CesiumAsync::AsyncSystem& asyncSystem,
    const std::shared_ptr<CesiumAsync::IAssetAccessor>& pAssetAccessor,
    const std::shared_ptr<spdlog::logger>& pLogger,
    const TilesetContentOptions& contentOptions,
    const std::shared_ptr<CesiumAsync::IAssetRequest>& pCompletedRequest,
    const CesiumGeospatial::Ellipsoid& ellipsoid,
    bool allowLayerJson,
    const UnsupportedFormatMessageCallback& unsupportedFormatMessage);

} // namespace Cesium3DTilesSelection
