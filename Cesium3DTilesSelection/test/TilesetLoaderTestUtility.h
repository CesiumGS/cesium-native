#pragma once

#include "TilesetGltfLoader.h"
#include "TilesetJsonLoader.h"

#include <CesiumNativeTests/SimpleAssetAccessor.h>
#include <CesiumNativeTests/SimpleAssetRequest.h>

#include <filesystem>
#include <memory>
#include <string>

namespace Cesium3DTilesSelection {

struct TileLoadResult;
class Tile;
class TilesetContentLoader;

std::map<std::string, std::shared_ptr<CesiumNativeTests::SimpleAssetRequest>>
createMockCompletedRequests(
    const std::filesystem::path& path,
    const std::vector<std::string>& files);

TilesetExternals createMockJsonTilesetExternals(
    const std::string& tilesetPath,
    std::shared_ptr<CesiumNativeTests::SimpleAssetAccessor>& pAssetAccessor);

TilesetContentLoaderResult<TilesetJsonLoader>
createTilesetJsonLoader(const std::filesystem::path& tilesetPath);

TilesetContentLoaderResult<TilesetGltfLoader>
createTilesetGltfLoader(const std::filesystem::path& tilesetPath);

TileLoadResult mockLoadTileContent(
    const std::filesystem::path& tilePath,
    TilesetContentLoader& loader,
    Tile& tile);

} // namespace Cesium3DTilesSelection
