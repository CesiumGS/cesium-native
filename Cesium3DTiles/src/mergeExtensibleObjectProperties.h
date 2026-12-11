#include <CesiumUtility/ExtensibleObject.h>

#include <utility>

namespace Cesium3DTiles {
/**
 * @brief Moves the extensible object properties from one @ref
 * CesiumUtility::ExtensibleObject to another. If the destination object already
 * contains a property of the same name, it will be overridden by the one in the
 * source object.
 *
 * Extensions are excluded, since they are not necessarily transferrable between
 * object types.
 *
 * @param destination The destination @ref CesiumUtility::ExtensibleObject.
 * @param source The source @ref CesiumUtility::ExtensibleObject.
 */
void mergeExtensibleObjectProperties(
    CesiumUtility::ExtensibleObject& destination,
    CesiumUtility::ExtensibleObject& source);
} // namespace Cesium3DTiles
