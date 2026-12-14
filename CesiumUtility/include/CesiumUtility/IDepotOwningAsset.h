#pragma once

namespace CesiumUtility {

/**
 * @brief An interface representing the depot that owns a @ref SharedAsset.
 * This interface is an implementation detail of the shared asset system and
 * should not be used directly.
 *
 * @ref SharedAsset has a pointer to the asset depot that owns it using this
 * interface, rather than a complete @ref CesiumAsync::SharedAssetDepot, in
 * order to "erase" the type of the asset key. This allows SharedAsset to be
 * templatized only on the asset type, not on the asset key type.
 */
template <typename TAssetType> class IDepotOwningAsset {
public:
  virtual ~IDepotOwningAsset() = default;

  /**
   * @brief Marks the given asset as a candidate for deletion.
   * Should only be called by @ref SharedAsset. May be called from any thread.
   *
   * When @p threadOwnsDepotLock is false, the caller still holds one reference
   * and has not decremented it. The implementation takes the depot lock, does
   * that decrement, and only then marks the asset for deletion if the count
   * reached zero. A zero count published before the lock is held can be freed
   * by another thread while the caller is still waiting on the lock. Callers
   * that are not dropping the last reference decrement the count themselves
   * and do not call this method.
   *
   * When @p threadOwnsDepotLock is true, the caller already holds the depot
   * lock and has already decremented the reference count.
   *
   * @param asset The asset to mark for deletion.
   * @param threadOwnsDepotLock True if the calling thread already owns the
   * depot lock and has already decremented the reference count; otherwise,
   * false.
   */
  virtual void
  markDeletionCandidate(const TAssetType& asset, bool threadOwnsDepotLock) = 0;

  /**
   * @brief Unmarks the given asset as a candidate for deletion.
   * Should only be called by @ref SharedAsset. May be called from any thread.
   *
   * @param asset The asset to unmark for deletion.
   * @param threadOwnsDepotLock True if the calling thread already owns the
   * depot lock; otherwise, false.
   */
  virtual void unmarkDeletionCandidate(
      const TAssetType& asset,
      bool threadOwnsDepotLock) = 0;
};

} // namespace CesiumUtility
