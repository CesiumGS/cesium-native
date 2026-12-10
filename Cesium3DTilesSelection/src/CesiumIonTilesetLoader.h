#pragma once

#include "CesiumAsync/IAssetAccessor.h"

#include <Cesium3DTilesSelection/TilesetContentLoader.h>
#include <Cesium3DTilesSelection/TilesetContentLoaderResult.h>
#include <Cesium3DTilesSelection/TilesetExternals.h>

#include <functional>
#include <string>

namespace CesiumAsync {
class CesiumIonAssetAccessor;
}

namespace Cesium3DTilesSelection {

class CesiumIonTilesetLoader : public TilesetContentLoader {
public:
  using AuthorizationHeaderChangeListener = std::function<
      void(const std::string& header, const std::string& headerValue)>;

  CesiumIonTilesetLoader(
      std::string&& url,
      std::string&& ionAccessToken,
      std::unique_ptr<TilesetContentLoader>&& pAggregatedLoader,
      AuthorizationHeaderChangeListener&& headerChangeListener,
      const CesiumGeospatial::Ellipsoid& ellipsoid CESIUM_DEFAULT_ELLIPSOID);

  virtual ~CesiumIonTilesetLoader() noexcept;

  CesiumAsync::Future<TileLoadResult>
  loadTileContent(const TileLoadInput& loadInput) override;

  TileChildrenResult createTileChildren(
      const Tile& tile,
      const CesiumGeospatial::Ellipsoid& ellipsoid) override;

  static CesiumAsync::Future<TilesetContentLoaderResult<CesiumIonTilesetLoader>>
  createLoader(
      const TilesetExternals& externals,
      const TilesetContentOptions& contentOptions,
      int64_t ionAssetID,
      const std::string& ionAccessToken,
      const std::string& ionAssetEndpointUrl,
      const AuthorizationHeaderChangeListener& headerChangeListener,
      bool showCreditsOnScreen,
      const CesiumGeospatial::Ellipsoid& ellipsoid CESIUM_DEFAULT_ELLIPSOID);

protected:
  /**
   * @brief Creates a loader for the given Cesium ion endpoint URL.
   *
   * This may be called from any thread. The endpoint cache and Cesium ion
   * endpoint response are always processed in the main thread.
   */
  static CesiumAsync::Future<TilesetContentLoaderResult<CesiumIonTilesetLoader>>
  createLoader(
      const TilesetExternals& externals,
      const TilesetContentOptions& contentOptions,
      const std::string& url,
      const std::string& ionAccessToken,
      bool needsAuthHeader,
      const AuthorizationHeaderChangeListener& headerChangeListener,
      bool showCreditsOnScreen,
      const CesiumGeospatial::Ellipsoid& ellipsoid CESIUM_DEFAULT_ELLIPSOID);

  /**
   * @brief Same as {@link createLoader}, but must be called from the main
   * thread because it accesses the (unsynchronized) endpoint cache.
   */
  static CesiumAsync::Future<TilesetContentLoaderResult<CesiumIonTilesetLoader>>
  mainThreadCreateLoader(
      const TilesetExternals& externals,
      const TilesetContentOptions& contentOptions,
      const std::string& url,
      const std::string& ionAccessToken,
      bool needsAuthHeader,
      const AuthorizationHeaderChangeListener& headerChangeListener,
      bool showCreditsOnScreen,
      const CesiumGeospatial::Ellipsoid& ellipsoid CESIUM_DEFAULT_ELLIPSOID);

  /**
   * @brief Retries loader creation if it failed with a 401. Must be called
   * from the main thread.
   */
  static CesiumAsync::Future<TilesetContentLoaderResult<CesiumIonTilesetLoader>>
  refreshTokenIfNeeded(
      const TilesetExternals& externals,
      const TilesetContentOptions& contentOptions,
      const std::string& url,
      const std::string& ionAccessToken,
      bool needsAuthHeader,
      const AuthorizationHeaderChangeListener& headerChangeListener,
      bool showCreditsOnScreen,
      TilesetContentLoaderResult<CesiumIonTilesetLoader>&& result,
      const CesiumGeospatial::Ellipsoid& ellipsoid CESIUM_DEFAULT_ELLIPSOID);

protected:
  void setOwnerOfNestedLoaders(TilesetContentManager& owner) noexcept override;

private:
  CesiumGeospatial::Ellipsoid _ellipsoid;
  std::string _url;
  std::string _ionAccessToken;
  std::unique_ptr<TilesetContentLoader> _pAggregatedLoader;
  AuthorizationHeaderChangeListener _headerChangeListener;
  std::shared_ptr<spdlog::logger> _pLogger;
  std::shared_ptr<CesiumAsync::IAssetAccessor> _pTilesetAccessor;
  std::shared_ptr<CesiumAsync::CesiumIonAssetAccessor> _pIonAccessor;
};
} // namespace Cesium3DTilesSelection
