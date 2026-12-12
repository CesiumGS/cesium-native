#include "decodeSpz.h"

#include <CesiumGltf/Accessor.h>
#include <CesiumGltf/Buffer.h>
#include <CesiumGltf/BufferView.h>
#include <CesiumGltf/ExtensionKhrGaussianSplatting.h>
#include <CesiumGltf/ExtensionKhrGaussianSplattingCompressionSpz2.h>
#include <CesiumGltf/Mesh.h>
#include <CesiumGltf/MeshPrimitive.h>
#include <CesiumGltf/Model.h>
#include <CesiumGltf/PropertyType.h>
#include <CesiumGltfReader/GltfReader.h>
#include <CesiumUtility/Assert.h>
#include <CesiumUtility/JsonValue.h>
#include <CesiumUtility/Tracing.h>

#include <fmt/format.h>
#include <glm/common.hpp>
#include <glm/ext/vector_float3.hpp>
#include <load-spz.h>
#include <splat-types.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace CesiumGltfReader {
namespace {

const std::string ALTERNATE_EXT_NAME1 = "KHR_spz_gaussian_splats_compression";
const std::string ALTERNATE_EXT_NAME2 =
    "KHR_gaussian_splatting_compression_spz";

// The normalization constant for the zeroth-order spherical harmonic, used to
// calculate the diffuse color (stored in `COLOR_0`). The constant is equivalent
// to `0.5 * sqrt(1/pi)`. We can't write the expression itself here as std::sqrt
// isn't constexpr in this version of C++, so this is its result as a float.
const float SH0 = 0.28209478f;

std::optional<spz::GaussianCloud> decodeBufferViewToGaussianCloud(
    GltfReaderResult& readGltf,
    CesiumGltf::Model& model,
    const CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2& spz) {
  CESIUM_TRACE("CesiumGltfReader::decodeBufferViewToGaussianCloud");

  CesiumGltf::BufferView* pBufferView =
      CesiumGltf::Model::getSafe(&model.bufferViews, spz.bufferView);
  if (!pBufferView) {
    readGltf.warnings.emplace_back("SPZ bufferView index is invalid.");
    return std::nullopt;
  }

  const CesiumGltf::BufferView& bufferView = *pBufferView;

  CesiumGltf::Buffer* pBuffer =
      CesiumGltf::Model::getSafe(&model.buffers, bufferView.buffer);
  if (!pBuffer) {
    readGltf.warnings.emplace_back(
        "SPZ bufferView has an invalid buffer index.");
    return std::nullopt;
  }

  CesiumGltf::Buffer& buffer = *pBuffer;

  if (bufferView.byteOffset < 0 || bufferView.byteLength < 0 ||
      bufferView.byteOffset + bufferView.byteLength >
          static_cast<int64_t>(buffer.cesium.data.size())) {
    readGltf.warnings.emplace_back("SPZ bufferView extends beyond its buffer.");
    return std::nullopt;
  }

  spz::GaussianCloud gaussians = spz::loadSpz(
      reinterpret_cast<uint8_t*>(
          buffer.cesium.data.data() + bufferView.byteOffset),
      static_cast<int32_t>(bufferView.byteLength),
      spz::UnpackOptions{spz::CoordinateSystem::UNSPECIFIED});

  return gaussians;
}

CesiumGltf::Accessor* findAccessor(
    GltfReaderResult& readGltf,
    CesiumGltf::Model& model,
    CesiumGltf::MeshPrimitive& primitive,
    const std::string& attributeName) {
  const std::unordered_map<std::string, int32_t>::iterator attributeIt =
      primitive.attributes.find(attributeName);
  if (attributeIt == primitive.attributes.end()) {
    readGltf.warnings.emplace_back(
        "Failed to find " + attributeName +
        " attribute on KHR_gaussian_splatting_compression_spz_2 primitive");
    return nullptr;
  }

  CesiumGltf::Accessor* pAccessor =
      CesiumGltf::Model::getSafe(&model.accessors, attributeIt->second);
  if (!pAccessor) {
    readGltf.warnings.emplace_back(
        "Failed to find accessor at index " +
        std::to_string(attributeIt->second));
    return nullptr;
  }

  return pAccessor;
}

CesiumGltf::Accessor* addAccessor(
    CesiumGltf::Model& model,
    CesiumGltf::MeshPrimitive& primitive,
    const std::string& attributeName,
    const std::string& type,
    int32_t componentType) {
  CesiumGltf::Accessor& accessor = model.accessors.emplace_back();
  accessor.type = type;
  accessor.componentType = componentType;
  primitive.attributes[attributeName] =
      static_cast<int32_t>(model.accessors.size() - 1);
  return &accessor;
}

void copyShCoeff(
    GltfReaderResult& readGltf,
    CesiumGltf::Model& model,
    CesiumGltf::MeshPrimitive& primitive,
    CesiumGltf::Buffer& buffer,
    const spz::GaussianCloud& gaussian,
    int degree,
    int coeffIndex) {
  // Each splat stores the coefficients of every degree up to
  // `gaussian.shDegree`, so the distance between splats depends on the file's
  // SH degree, not on the degree being copied. A degree `d` has `2d + 1`
  // coefficients, and all degrees up to `d` add up to `(d + 1)^2 - 1`, each
  // made of 3 floats.
  const size_t base = static_cast<size_t>(degree * degree - 1) * 3;
  const size_t stride =
      static_cast<size_t>(
          (gaussian.shDegree + 1) * (gaussian.shDegree + 1) - 1) *
      3;

  CesiumGltf::Accessor* pAccessor = findAccessor(
      readGltf,
      model,
      primitive,
      fmt::format(
          "KHR_gaussian_splatting:SH_DEGREE_{}_COEF_{}",
          degree,
          coeffIndex));
  if (!pAccessor) {
    return;
  }

  // Some gaussian splats seem to set this value as VEC4, even though the spec
  // requires VEC3.
  pAccessor->type = CesiumGltf::Accessor::Type::VEC3;
  pAccessor->componentType = CesiumGltf::Accessor::ComponentType::FLOAT;

  pAccessor->bufferView = static_cast<int32_t>(model.bufferViews.size());
  CesiumGltf::BufferView& bufferView = model.bufferViews.emplace_back();
  bufferView.buffer = static_cast<int32_t>(model.buffers.size() - 1);
  bufferView.byteLength = static_cast<int64_t>(
      sizeof(float) * static_cast<size_t>(gaussian.numPoints) * 3);

  size_t start = buffer.cesium.data.size();
  bufferView.byteOffset = static_cast<int64_t>(start);
  buffer.cesium.data.resize(start + static_cast<size_t>(bufferView.byteLength));
  for (size_t i = 0; i < static_cast<size_t>(gaussian.numPoints); i++) {
    const size_t idx = i * stride + base + static_cast<size_t>(coeffIndex) * 3;
    std::memcpy(
        buffer.cesium.data.data() + start,
        gaussian.sh.data() + idx,
        sizeof(float) * 3);
    start += sizeof(float) * 3;
  }
}

template <typename ComponentT>
size_t createBufferViewFor(
    CesiumGltf::Model& model,
    CesiumGltf::Buffer& buffer,
    CesiumGltf::Accessor& accessor,
    size_t numElements) {
  accessor.bufferView = static_cast<int32_t>(model.bufferViews.size());
  CesiumGltf::BufferView& bufferView = model.bufferViews.emplace_back();
  bufferView.buffer = static_cast<int32_t>(model.buffers.size() - 1);
  bufferView.byteLength =
      static_cast<int64_t>(numElements * sizeof(ComponentT));

  size_t start = buffer.cesium.data.size();
  buffer.cesium.data.resize(start + static_cast<size_t>(bufferView.byteLength));
  bufferView.byteOffset = static_cast<int64_t>(start);
  return start;
}

template <typename ComponentT> ComponentT toNormalizedComponent(float val);
template <> float toNormalizedComponent(float val) { return val; }
template <> uint8_t toNormalizedComponent(float val) {
  return static_cast<uint8_t>(std::clamp(val, 0.0f, 1.0f) * 255.0f);
}
template <> uint16_t toNormalizedComponent(float val) {
  return static_cast<uint16_t>(std::clamp(val, 0.0f, 1.0f) * 65535.0f);
}
template <> int8_t toNormalizedComponent(float val) {
  return static_cast<int8_t>(std::clamp(val, -1.0f, 1.0f) * 127.0f);
}
template <> int16_t toNormalizedComponent(float val) {
  return static_cast<int16_t>(std::clamp(val, -1.0f, 1.0f) * 32767.0f);
}

template <typename ComponentT>
void writeColorAccessor(
    const spz::GaussianCloud& gaussian,
    CesiumGltf::Model& model,
    CesiumGltf::Buffer& buffer,
    CesiumGltf::Accessor& colorAccessor) {
  size_t start = createBufferViewFor<ComponentT>(
      model,
      buffer,
      colorAccessor,
      gaussian.colors.size() + gaussian.alphas.size());

  for (size_t i = 0; i < gaussian.alphas.size(); i++) {
    std::byte* pBase =
        buffer.cesium.data.data() + start + i * sizeof(ComponentT) * 4;
    const ComponentT r =
        toNormalizedComponent<ComponentT>(gaussian.colors[i * 3] * SH0 + 0.5f);
    const ComponentT g = toNormalizedComponent<ComponentT>(
        gaussian.colors[i * 3 + 1] * SH0 + 0.5f);
    const ComponentT b = toNormalizedComponent<ComponentT>(
        gaussian.colors[i * 3 + 2] * SH0 + 0.5f);
    const ComponentT a = toNormalizedComponent<ComponentT>(
        1.0f / (1.0f + std::exp(-gaussian.alphas[i])));
    memcpy(pBase, &r, sizeof(ComponentT));
    memcpy(pBase + sizeof(ComponentT), &g, sizeof(ComponentT));
    memcpy(pBase + 2 * sizeof(ComponentT), &b, sizeof(ComponentT));
    memcpy(pBase + 3 * sizeof(ComponentT), &a, sizeof(ComponentT));
  }
}

float convertNoop(float val) { return val; }

float convertSigmoid(float val) { return 1.0f / (1.0f + std::exp(-val)); }

float convertLogToLinear(float val) { return std::exp(val); }

typedef float (*ConvertFunctionSig)(float);
template <typename ComponentT, ConvertFunctionSig FunctionT>
void writeConvertedAccessor(
    const std::vector<float>& input,
    CesiumGltf::Model& model,
    CesiumGltf::Buffer& buffer,
    CesiumGltf::Accessor& accessor) {
  size_t start =
      createBufferViewFor<ComponentT>(model, buffer, accessor, input.size());
  if (input.size() == 0) {
    return;
  }
  for (size_t i = 0; i < input.size(); i++) {
    std::byte* pBase =
        buffer.cesium.data.data() + start + i * sizeof(ComponentT);
    ComponentT value = toNormalizedComponent<ComponentT>(FunctionT(input[i]));
    memcpy(pBase, &value, sizeof(ComponentT));
  }
}

void coerceToFloatAndWarn(
    GltfReaderResult& readGltf,
    const SpzDecoderOptions& options,
    const std::string& accessorName,
    CesiumGltf::Accessor& accessor) {
  if (accessor.componentType != CesiumGltf::Accessor::ComponentType::FLOAT) {
    if (!options.forceFloatAccessors) {
      const std::string prevComponentTypeName =
          CesiumGltf::convertPropertyComponentTypeToString(
              CesiumGltf::convertAccessorComponentTypeToPropertyComponentType(
                  accessor.componentType));
      readGltf.warnings.push_back(fmt::format(
          "SPZ glTF {} accessor is "
          "unsupported type {} - changing type to FLOAT",
          accessorName,
          prevComponentTypeName));
    }
    accessor.componentType = CesiumGltf::Accessor::ComponentType::FLOAT;
  }
}

template <ConvertFunctionSig FunctionT>
void writeOpacityAccessor(
    GltfReaderResult& readGltf,
    CesiumGltf::Model& model,
    const SpzDecoderOptions& options,
    const spz::GaussianCloud& gaussian,
    CesiumGltf::Buffer& buffer,
    CesiumGltf::Accessor& accessor) {
  accessor.type = CesiumGltf::Accessor::Type::SCALAR;
  switch (accessor.componentType) {
  case CesiumGltf::Accessor::ComponentType::UNSIGNED_BYTE:
    writeConvertedAccessor<uint8_t, FunctionT>(
        gaussian.alphas,
        model,
        buffer,
        accessor);
    break;
  case CesiumGltf::Accessor::ComponentType::UNSIGNED_SHORT:
    writeConvertedAccessor<uint16_t, FunctionT>(
        gaussian.alphas,
        model,
        buffer,
        accessor);
    break;
  default:
    coerceToFloatAndWarn(
        readGltf,
        options,
        "KHR_gaussian_splatting:OPACITY",
        accessor);
    writeConvertedAccessor<float, FunctionT>(
        gaussian.alphas,
        model,
        buffer,
        accessor);
    break;
  }
}

template <ConvertFunctionSig FunctionT>
void writeScaleAccessor(
    GltfReaderResult& readGltf,
    CesiumGltf::Model& model,
    const SpzDecoderOptions& options,
    const spz::GaussianCloud& gaussian,
    CesiumGltf::Buffer& buffer,
    CesiumGltf::Accessor& accessor) {
  accessor.type = CesiumGltf::Accessor::Type::VEC3;
  if (!options.forceFloatAccessors &&
      accessor.componentType ==
          CesiumGltf::Accessor::ComponentType::UNSIGNED_BYTE) {
    writeConvertedAccessor<uint8_t, FunctionT>(
        gaussian.scales,
        model,
        buffer,
        accessor);
  } else if (
      !options.forceFloatAccessors &&
      accessor.componentType ==
          CesiumGltf::Accessor::ComponentType::UNSIGNED_SHORT) {
    writeConvertedAccessor<uint16_t, FunctionT>(
        gaussian.scales,
        model,
        buffer,
        accessor);
  } else {
    coerceToFloatAndWarn(
        readGltf,
        options,
        "KHR_gaussian_splatting:SCALE",
        accessor);
    writeConvertedAccessor<float, FunctionT>(
        gaussian.scales,
        model,
        buffer,
        accessor);
  }
}

void decodePrimitive(
    const SpzDecoderOptions& options,
    GltfReaderResult& readGltf,
    CesiumGltf::Model& model,
    CesiumGltf::MeshPrimitive& primitive,
    CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2& spz) {
  CESIUM_TRACE("CesiumGltfReader::decodePrimitive");

  const std::optional<spz::GaussianCloud> gaussian =
      decodeBufferViewToGaussianCloud(readGltf, model, spz);
  if (!gaussian) {
    return;
  }

  if (gaussian->numPoints == 0) {
    readGltf.warnings.emplace_back(
        "Gaussian cloud has zero points. Ignoring primitive.");
    return;
  }

  if ((static_cast<size_t>(gaussian->numPoints) * 3) !=
      gaussian->positions.size()) {
    readGltf.errors.emplace_back(
        "Invalid Gaussian cloud: positions size does not match numPoints.");
    return;
  }

  // Validate bounds before continuing.
  if (gaussian->colors.size() != gaussian->alphas.size() * 3) {
    // Should be an equal pairing of RGB to A. If there isn't we're in danger of
    // going off the end of the buffer.
    readGltf.errors.emplace_back(
        "Invalid Gaussian cloud: colors size does not match alphas size.");
    return;
  }

  // Make a best guess on the size of the buffer we will need.
  // If we need more, `createBufferViewFor` will resize.
  const size_t bufferLength =
      sizeof(float) *
      (gaussian->positions.size() + gaussian->scales.size() +
       gaussian->scales.size() + gaussian->rotations.size() +
       gaussian->alphas.size() + gaussian->colors.size() + gaussian->sh.size());

  CesiumGltf::Buffer& buffer = model.buffers.emplace_back();
  buffer.byteLength = static_cast<int64_t>(bufferLength);
  buffer.cesium.data.reserve(bufferLength);

  // Position can be copied verbatim
  CesiumGltf::Accessor* pPosAccessor =
      findAccessor(readGltf, model, primitive, "POSITION");
  if (pPosAccessor) {
    pPosAccessor->type = CesiumGltf::Accessor::Type::VEC3;
    size_t start = createBufferViewFor<float>(
        model,
        buffer,
        *pPosAccessor,
        gaussian->positions.size());
    // By this point we know:
    // - `numPoints` is > 0
    // - `numPoints * 3` == `positions.size()`
    // This should be enough to know that there is at least one set of XYZ
    // coordinates, and that `positions` has a size that's a multiple of three
    // (i.e. no dangling coordinates on the end). This should be enough to avoid
    // running off the end of the buffer.
    glm::vec3 min = glm::vec3(
        gaussian->positions[0],
        gaussian->positions[1],
        gaussian->positions[2]);
    glm::vec3 max = min;
    for (size_t i = 0; i < gaussian->positions.size(); i += 3) {
      glm::vec3 pos(
          gaussian->positions[i],
          gaussian->positions[i + 1],
          gaussian->positions[i + 2]);
      min = glm::min(min, pos);
      max = glm::max(max, pos);
      memcpy(
          buffer.cesium.data.data() + start + i * sizeof(float),
          &pos,
          sizeof(glm::vec3));
    }
    pPosAccessor->min = {min.x, min.y, min.z};
    pPosAccessor->max = {max.x, max.y, max.z};
  }

  CesiumGltf::Accessor* pRotAccessor = findAccessor(
      readGltf,
      model,
      primitive,
      "KHR_gaussian_splatting:ROTATION");
  if (pRotAccessor) {
    pRotAccessor->type = CesiumGltf::Accessor::Type::VEC4;
    if (!options.forceFloatAccessors &&
        pRotAccessor->componentType ==
            CesiumGltf::Accessor::ComponentType::BYTE) {
      writeConvertedAccessor<int8_t, convertNoop>(
          gaussian->rotations,
          model,
          buffer,
          *pRotAccessor);
    } else if (
        !options.forceFloatAccessors &&
        pRotAccessor->componentType ==
            CesiumGltf::Accessor::ComponentType::SHORT) {
      writeConvertedAccessor<int16_t, convertNoop>(
          gaussian->rotations,
          model,
          buffer,
          *pRotAccessor);
    } else {
      coerceToFloatAndWarn(
          readGltf,
          options,
          "KHR_gaussian_splatting:ROTATION",
          *pRotAccessor);
      writeConvertedAccessor<float, convertNoop>(
          gaussian->rotations,
          model,
          buffer,
          *pRotAccessor);
    }
  }

  // Color needs to be interleaved with alphas
  CesiumGltf::Accessor* pColorAccessor =
      findAccessor(readGltf, model, primitive, "COLOR_0");
  if (pColorAccessor) {
    pColorAccessor->type = CesiumGltf::Accessor::Type::VEC4;
    if (!options.forceFloatAccessors &&
        pColorAccessor->componentType ==
            CesiumGltf::Accessor::ComponentType::UNSIGNED_BYTE) {
      writeColorAccessor<uint8_t>(*gaussian, model, buffer, *pColorAccessor);
    } else if (
        !options.forceFloatAccessors &&
        pColorAccessor->componentType ==
            CesiumGltf::Accessor::ComponentType::UNSIGNED_SHORT) {
      writeColorAccessor<uint16_t>(*gaussian, model, buffer, *pColorAccessor);
    } else {
      coerceToFloatAndWarn(readGltf, options, "COLOR_0", *pColorAccessor);
      writeColorAccessor<float>(*gaussian, model, buffer, *pColorAccessor);
    }
  }

  // Write alpha to KHR_gaussian_splatting:OPACITY accessor
  CesiumGltf::Accessor* pOpacityAccessor = findAccessor(
      readGltf,
      model,
      primitive,
      "KHR_gaussian_splatting:OPACITY");
  if (!pOpacityAccessor) {
    // Attribute is required by spec and we want runtimes to be able to count on
    // having raw alpha data available.
    pOpacityAccessor = addAccessor(
        model,
        primitive,
        "KHR_gaussian_splatting:OPACITY",
        CesiumGltf::Accessor::Type::SCALAR,
        CesiumGltf::Accessor::ComponentType::FLOAT);
    pOpacityAccessor->count = static_cast<int64_t>(gaussian->alphas.size());
  }

  CESIUM_ASSERT(pOpacityAccessor);

  if (options.applySigmoidToOpacity) {
    writeOpacityAccessor<convertSigmoid>(
        readGltf,
        model,
        options,
        *gaussian,
        buffer,
        *pOpacityAccessor);
  } else {
    writeOpacityAccessor<convertNoop>(
        readGltf,
        model,
        options,
        *gaussian,
        buffer,
        *pOpacityAccessor);
  }

  // Write color to KHR_gaussian_splatting:SH_DEGREE_0_COEF_0 accessor
  CesiumGltf::Accessor* pDegree0Accessor = findAccessor(
      readGltf,
      model,
      primitive,
      "KHR_gaussian_splatting:SH_DEGREE_0_COEF_0");
  if (!pDegree0Accessor) {
    // Attribute is required by spec and we want runtimes to be able to count on
    // having raw SH0 data.
    pDegree0Accessor = addAccessor(
        model,
        primitive,
        "KHR_gaussian_splatting:SH_DEGREE_0_COEF_0",
        CesiumGltf::Accessor::Type::VEC3,
        CesiumGltf::Accessor::ComponentType::FLOAT);
    pDegree0Accessor->count = static_cast<int64_t>(gaussian->colors.size() / 3);
  }

  CESIUM_ASSERT(pDegree0Accessor);

  {
    pDegree0Accessor->type = CesiumGltf::Accessor::Type::VEC3;
    coerceToFloatAndWarn(
        readGltf,
        options,
        "KHR_gaussian_splatting:SH_DEGREE_0_COEF_0",
        *pDegree0Accessor);

    // Just being defensive here. Without this, we might start the for loop on a
    // valid index that doesn't have a complete set of RGB components, and
    // memcpy to somewhere we don't intend to.
    const size_t rem = gaussian->colors.size() % 3;
    if (rem > 0) {
      readGltf.warnings.emplace_back(fmt::format(
          "SPZ glTF KHR_gaussian_splatting:SH_DEGREE_0_COEF_0 accessor has {} "
          "extra color components that will be ignored",
          rem));
    }

    // For all normal SPZ files `rem` should be 0, but if it's not, avoid
    // processing the extra components.
    const size_t numElements = gaussian->colors.size() - rem;

    size_t start = createBufferViewFor<float>(
        model,
        buffer,
        *pDegree0Accessor,
        numElements);
    for (size_t i = 0; i < numElements; i += 3) {
      std::byte* pBase = buffer.cesium.data.data() + start + i * sizeof(float);
      memcpy(pBase, &gaussian->colors[i], sizeof(float));
      memcpy(pBase + sizeof(float), &gaussian->colors[i + 1], sizeof(float));
      memcpy(
          pBase + 2 * sizeof(float),
          &gaussian->colors[i + 2],
          sizeof(float));
    }
  }

  // Scale needs to be converted
  CesiumGltf::Accessor* pScaleAccessor =
      findAccessor(readGltf, model, primitive, "KHR_gaussian_splatting:SCALE");
  if (pScaleAccessor) {
    if (options.preserveLogScaleValues) {
      writeScaleAccessor<convertNoop>(
          readGltf,
          model,
          options,
          *gaussian,
          buffer,
          *pScaleAccessor);
    } else {
      writeScaleAccessor<convertLogToLinear>(
          readGltf,
          model,
          options,
          *gaussian,
          buffer,
          *pScaleAccessor);
    }
  }

  if (gaussian->shDegree > 0) {
    for (int i = 0; i < 3; i++) {
      copyShCoeff(readGltf, model, primitive, buffer, *gaussian, 1, i);
    }
  }

  if (gaussian->shDegree > 1) {
    for (int i = 0; i < 5; i++) {
      copyShCoeff(readGltf, model, primitive, buffer, *gaussian, 2, i);
    }
  }

  if (gaussian->shDegree > 2) {
    for (int i = 0; i < 7; i++) {
      copyShCoeff(readGltf, model, primitive, buffer, *gaussian, 3, i);
    }
  }
}

CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2*
addExtensionFromJsonValue(
    const std::string& extName,
    CesiumGltfReader::GltfReaderResult& readGltf,
    CesiumGltf::ExtensionKhrGaussianSplatting& splatting,
    const CesiumUtility::JsonValue& khrJson) {
  if (!khrJson.isObject()) {
    readGltf.errors.push_back(fmt::format("Invalid {} extension", extName));
    return nullptr;
  }

  const CesiumUtility::JsonValue::Object::const_iterator it =
      khrJson.getObject().find("bufferView");
  if (it == khrJson.getObject().end()) {
    readGltf.errors.push_back(
        fmt::format("No `bufferView` property found on {} extension", extName));
    return nullptr;
  }

  if (!it->second.isInt64() && !it->second.isUint64()) {
    readGltf.errors.push_back(fmt::format(
        "`bufferView` property on {} extension must be an integer value",
        extName));
    return nullptr;
  }

  CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2& ext =
      splatting.addExtension<
          CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2>();
  ext.bufferView = it->second.isInt64()
                       ? static_cast<int32_t>(it->second.getInt64())
                       : static_cast<int32_t>(it->second.getUint64());
  return &ext;
}

// Maps attribute names from older versions of the extension to the names from
// the current version of the extension.
void fixAttributeNames(CesiumGltf::MeshPrimitive& primitive) {
  std::vector<std::string> attributesToConvert;
  attributesToConvert.reserve(primitive.attributes.size());
  for (const std::pair<const std::string, int32_t>& attribute :
       primitive.attributes) {
    if (attribute.first == "_SCALE" || attribute.first == "_ROTATION" ||
        attribute.first.starts_with("_SH_DEGREE_")) {
      attributesToConvert.push_back(attribute.first);
    }
  }

  for (const std::string& oldName : attributesToConvert) {
    const int32_t accessorIndex = primitive.attributes[oldName];
    primitive.attributes.erase(oldName);
    primitive.attributes.emplace(
        "KHR_gaussian_splatting:" + oldName.substr(1),
        accessorIndex);
  }
}

CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2*
getAndMaybeConvertSpzExtension(
    CesiumGltfReader::GltfReaderResult& readGltf,
    CesiumGltf::MeshPrimitive& primitive,
    CesiumGltf::ExtensionKhrGaussianSplatting& splatting) {

  // Check for the real thing.
  CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2* pSpz =
      splatting.getExtension<
          CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2>();
  if (pSpz) {
    return pSpz;
  }

  // Check for the old versions.
  const CesiumUtility::JsonValue* pKhrSpz =
      primitive.getGenericExtension(ALTERNATE_EXT_NAME1);
  if (pKhrSpz != nullptr) {
    CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2* pResult =
        addExtensionFromJsonValue(
            ALTERNATE_EXT_NAME1,
            readGltf,
            splatting,
            *pKhrSpz);
    primitive.extensions.erase(ALTERNATE_EXT_NAME1);
    return pResult;
  }

  const CesiumUtility::JsonValue* pSpzNoVersion =
      splatting.getGenericExtension(ALTERNATE_EXT_NAME2);
  if (pSpzNoVersion != nullptr) {
    CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2* pResult =
        addExtensionFromJsonValue(
            ALTERNATE_EXT_NAME2,
            readGltf,
            splatting,
            *pSpzNoVersion);
    primitive.extensions.erase(ALTERNATE_EXT_NAME2);
    return pResult;
  }

  return nullptr;
}
} // namespace

void decodeSpz(
    CesiumGltfReader::GltfReaderResult& readGltf,
    const SpzDecoderOptions& options) {
  CESIUM_TRACE("CesiumGltfReader::decodeSpz");
  if (!readGltf.model) {
    return;
  }

  CesiumGltf::Model& model = readGltf.model.value();

  for (CesiumGltf::Mesh& mesh : model.meshes) {
    for (CesiumGltf::MeshPrimitive& primitive : mesh.primitives) {
      // KHR_spz_gaussian_splats_compression has no KHR_gaussian_splatting
      // extension attached Just throw one on there to make this easier
      if (primitive.extensions.contains(ALTERNATE_EXT_NAME1)) {
        primitive.addExtension<CesiumGltf::ExtensionKhrGaussianSplatting>();
      }

      CesiumGltf::ExtensionKhrGaussianSplatting* pSplat =
          primitive.getExtension<CesiumGltf::ExtensionKhrGaussianSplatting>();
      if (!pSplat) {
        continue;
      }

      CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2* pSpz =
          getAndMaybeConvertSpzExtension(readGltf, primitive, *pSplat);
      if (!pSpz) {
        continue;
      }

      fixAttributeNames(primitive);
      decodePrimitive(options, readGltf, model, primitive, *pSpz);

      // Remove the SPZ extension as it no longer applies.
      pSplat->extensions.erase(
          CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2::
              ExtensionName);
    }
  }

  model.removeExtensionRequired(
      CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2::ExtensionName);
  model.removeExtensionRequired(ALTERNATE_EXT_NAME1);
  model.removeExtensionRequired(ALTERNATE_EXT_NAME2);
}

bool hasSpzExtension(GltfReaderResult& readGltf) {
  CESIUM_ASSERT(readGltf.model);

  if (readGltf.model->isExtensionUsed(
          CesiumGltf::ExtensionKhrGaussianSplattingCompressionSpz2::
              ExtensionName)) {
    return true;
  }

  if (readGltf.model->isExtensionUsed(ALTERNATE_EXT_NAME1)) {
    return true;
  }

  if (readGltf.model->isExtensionUsed(ALTERNATE_EXT_NAME2)) {
    return true;
  }

  return false;
}
} // namespace CesiumGltfReader
