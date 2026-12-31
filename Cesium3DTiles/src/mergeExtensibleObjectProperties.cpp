#include "mergeExtensibleObjectProperties.h"

#include <CesiumUtility/ExtensibleObject.h>

#include <utility>

namespace Cesium3DTiles {
void mergeExtensibleObjectProperties(
    CesiumUtility::ExtensibleObject& destination,
    CesiumUtility::ExtensibleObject& source) {
  for (auto& [key, value] : source.extras) {
    destination.extras[key] = std::move(value);
  }

  for (auto& [key, value] : source.unknownProperties) {
    destination.unknownProperties[key] = std::move(value);
  }
}

} // namespace Cesium3DTiles
