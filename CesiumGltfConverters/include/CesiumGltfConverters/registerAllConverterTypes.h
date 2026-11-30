#include <CesiumGltfConverters/Library.h>

namespace CesiumGltfConverters {

/**
 * @brief Register all content types that can be converted to glTF.
 *
 * @deprecated This is no longer required: the built-in converters are
 * registered automatically the first time @ref GltfConverters is used.
 */
[[deprecated("No longer required; converters are registered "
             "automatically.")]] CESIUMGLTFCONVERTERS_API void
registerAllConverterTypes() {}

} // namespace CesiumGltfConverters
