#include <CesiumAsync/AsyncSystem.h>
#include <CesiumGltf/Accessor.h>
#include <CesiumGltf/AccessorUtility.h>
#include <CesiumGltf/AccessorView.h>
#include <CesiumGltf/Buffer.h>
#include <CesiumGltf/BufferView.h>
#include <CesiumGltf/ExtensionBentleyMaterialsPointStyle.h>
#include <CesiumGltf/ExtensionBufferViewExtMeshoptCompression.h>
#include <CesiumGltf/ExtensionCesiumRTC.h>
#include <CesiumGltf/ExtensionExtMeshPrimitiveEdgeVisibility.h>
#include <CesiumGltf/ExtensionKhrDracoMeshCompression.h>
#include <CesiumGltf/ExtensionMaterialBentleyMaterialsLineStyle.h>
#include <CesiumGltf/ExtensionModelKhrLightsPunctual.h>
#include <CesiumGltf/ExtensionNodeKhrLightsPunctual.h>
#include <CesiumGltf/Image.h>
#include <CesiumGltf/Mesh.h>
#include <CesiumGltf/MeshPrimitive.h>
#include <CesiumGltf/Model.h>
#include <CesiumGltf/Node.h>
#include <CesiumGltfReader/GltfReader.h>
#include <CesiumImage/ImageAsset.h>
#include <CesiumJsonReader/JsonReaderOptions.h>
#include <CesiumNativeTests/SimpleAssetAccessor.h>
#include <CesiumNativeTests/SimpleAssetRequest.h>
#include <CesiumNativeTests/SimpleAssetResponse.h>
#include <CesiumNativeTests/SimpleTaskProcessor.h>
#include <CesiumNativeTests/TestContext.h>
#include <CesiumNativeTests/readFile.h>
#include <CesiumNativeTests/waitForFuture.h>
#include <CesiumUtility/JsonValue.h>
#include <CesiumUtility/Math.h>
#include <CesiumUtility/StringHelpers.h>

#include <doctest/doctest.h>
#include <fmt/format.h>
#include <glm/ext/matrix_double4x4.hpp>
#include <glm/ext/vector_float2.hpp>
#include <glm/ext/vector_float3.hpp>
#include <glm/ext/vector_float4.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace CesiumAsync;
using namespace CesiumGltf;
using namespace CesiumGltfReader;
using namespace CesiumImage;
using namespace CesiumUtility;
using namespace CesiumNativeTests;

TEST_CASE("CesiumGltfReader::GltfReader") {
  using namespace std::string_literals;

  std::string s = R"(
    {
      "accessors": [
        {
          "count": 4,
          "componentType": 5121,
          "type": "VEC2",
          "max": [
            1,
            2.2,
            3.3
          ],
          "min": [
            0,
            -1.2
          ]
        }
      ],
      "meshes": [
        {
          "primitives": [
            {
              "attributes": {
                "POSITION": 0,
                "NORMAL": 1
              },
              "targets": [
                {
                  "POSITION": 10,
                  "NORMAL": 11
                }
              ]
            }
          ]
        }
      ],
      "surprise": {
        "foo": true
      }
    }
  )";

  GltfReader reader;
  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()));
  CHECK(result.errors.empty());
  REQUIRE(result.model.has_value());

  Model& model = result.model.value();
  REQUIRE(model.accessors.size() == 1);
  CHECK(model.accessors[0].count == 4);
  CHECK(
      model.accessors[0].componentType ==
      Accessor::ComponentType::UNSIGNED_BYTE);
  CHECK(model.accessors[0].type == Accessor::Type::VEC2);
  REQUIRE(model.accessors[0].min.size() == 2);
  CHECK(model.accessors[0].min[0] == 0.0);
  CHECK(model.accessors[0].min[1] == -1.2);
  REQUIRE(model.accessors[0].max.size() == 3);
  CHECK(model.accessors[0].max[0] == 1.0);
  CHECK(model.accessors[0].max[1] == 2.2);
  CHECK(model.accessors[0].max[2] == 3.3);

  REQUIRE(model.meshes.size() == 1);
  REQUIRE(model.meshes[0].primitives.size() == 1);
  CHECK(model.meshes[0].primitives[0].attributes["POSITION"] == 0);
  CHECK(model.meshes[0].primitives[0].attributes["NORMAL"] == 1);

  REQUIRE(model.meshes[0].primitives[0].targets.size() == 1);
  CHECK(model.meshes[0].primitives[0].targets[0]["POSITION"] == 10);
  CHECK(model.meshes[0].primitives[0].targets[0]["NORMAL"] == 11);
}

namespace {
struct VertexAttributeRange {
  glm::vec3 positionRange;
  glm::vec3 normalRange;
  glm::vec2 texCoordRange;
};

template <typename T>
T getRange(const CesiumGltf::AccessorView<T>& accessorView) {
  T min{std::numeric_limits<float>::max()};
  T max{std::numeric_limits<float>::lowest()};
  for (int32_t i = 0; i < accessorView.size(); ++i) {
    const T& value = accessorView[i];
    for (glm::length_t j = 0; j < value.length(); ++j) {
      min[j] = glm::min<float>(min[j], value[j]);
      max[j] = glm::max<float>(max[j], value[j]);
    }
  }
  return max - min;
}

template <typename T> T getRange(const Model& model, int32_t accessor) {
  CesiumGltf::AccessorView<T> accessorView(model, accessor);
  REQUIRE(accessorView.status() == CesiumGltf::AccessorViewStatus::Valid);
  return getRange(accessorView);
}

VertexAttributeRange getVertexAttributeRange(const Model& model) {
  VertexAttributeRange var;
  model.forEachPrimitiveInScene(
      -1,
      [&var](
          const Model& model,
          const Node&,
          const Mesh&,
          const MeshPrimitive& primitive,
          const glm::dmat4& transform) {
        for (const std::pair<const std::string, int32_t>& attribute :
             primitive.attributes) {
          const std::string& attributeName = attribute.first;
          if (attributeName == "POSITION") {
            var.positionRange = glm::vec3(
                transform *
                glm::dvec4(getRange<glm::vec3>(model, attribute.second), 0));
          } else if (attributeName == "NORMAL") {
            var.normalRange =
                glm::normalize(getRange<glm::vec3>(model, attribute.second));
          } else if (attributeName.starts_with("TEXCOORD")) {
            var.texCoordRange = getRange<glm::vec2>(model, attribute.second);
          }
        }
      });
  return var;
}

template <typename T>
bool epsilonCompare(const T& v1, const T& v2, double epsilon) {
  for (glm::length_t i = 0; i < v1.length(); ++i) {
    if (!CesiumUtility::Math::equalsEpsilon(v1[i], v2[i], epsilon)) {
      return false;
    }
  }
  return true;
}
} // namespace

TEST_CASE("Can decompress meshes using EXT_meshopt_compression") {

  VertexAttributeRange originalVar;
  {
    GltfReader reader;
    GltfReaderResult result = reader.readGltf(readFile(
        CesiumGltfReader_TEST_DATA_DIR +
        std::string("/DucksMeshopt/Duck.glb")));
    const Model& model = result.model.value();

    // These extensions should be removed during the load process.
    CHECK(!model.isExtensionRequired(
        ExtensionBufferViewExtMeshoptCompression::ExtensionName));
    CHECK(!model.isExtensionUsed(
        ExtensionBufferViewExtMeshoptCompression::ExtensionName));
    CHECK(!model.isExtensionRequired("KHR_mesh_quantization"));
    CHECK(!model.isExtensionUsed("KHR_mesh_quantization"));

    originalVar = getVertexAttributeRange(model);
  }

  for (int n = 3; n <= 15; n += 3) {
    std::string filename = CesiumGltfReader_TEST_DATA_DIR +
                           std::string("/DucksMeshopt/Duck") + "-vp-" +
                           std::to_string(n) + "-vt-" + std::to_string(n) +
                           "-vn-" + std::to_string(n) + ".glb";
    if (std::filesystem::exists(filename)) {
      std::vector<std::byte> data = readFile(filename);
      GltfReader reader;
      GltfReaderResult result = reader.readGltf(data);
      REQUIRE(result.model);
      REQUIRE(result.warnings.empty());
      const Model& model = result.model.value();
      VertexAttributeRange compressedVar = getVertexAttributeRange(model);
      double error = 1.0f / (pow(2, n - 1));
      REQUIRE(epsilonCompare(
          originalVar.positionRange,
          compressedVar.positionRange,
          error));
      REQUIRE(epsilonCompare(
          originalVar.normalRange,
          compressedVar.normalRange,
          error));
      REQUIRE(epsilonCompare(
          originalVar.texCoordRange,
          compressedVar.texCoordRange,
          error));
    }
  }
}

namespace {
std::string writeMeshOptExtension(
    int64_t byteStride,
    int64_t count,
    int64_t byteOffset = 0,
    int64_t byteLength = 32) {
  return fmt::format(
      R"(
        {{
          "buffer": 0,
          "byteOffset": {},
          "byteLength": {},
          "mode": "ATTRIBUTES",
          "filter": "NONE",
          "byteStride": {},
          "count":{}
        }})",
      byteOffset,
      byteLength,
      byteStride,
      count);
}

std::vector<std::byte> writeMeshOptGltf(const std::string& extensionJson) {
  // A 32-byte all-zero buffer, large enough to pass the compressed range check.
  const std::string dataUri =
      "data:application/octet-stream;base64," + std::string(43, 'A') + "=";
  const std::string gltf = fmt::format(
      R"(
        {{
          "asset":{{
            "version": "2.0"
            }},
          "extensionsUsed": ["EXT_meshopt_compression"],
          "buffers":[
            {{
              "byteLength": 32,
              "uri": "{}"
            }}
          ],
          "bufferViews":[
            {{
              "buffer": 0,
              "byteOffset": 0,
              "byteLength": 32,
              "extensions": {{
                "EXT_meshopt_compression": {}
              }}
            }}
          ]
       }})",
      dataUri,
      extensionJson);
  const std::byte* pStart = reinterpret_cast<const std::byte*>(gltf.data());
  return std::vector<std::byte>(pStart, pStart + gltf.size());
}
} // namespace

TEST_CASE("Rejects malformed EXT_meshopt_compression bufferViews") {
  constexpr int64_t int64Max = std::numeric_limits<int64_t>::max();
  std::string extensionJson;

  SUBCASE("count times byteStride overflows to a small positive value") {
    // The reported proof-of-concept: 4 * (2^62 + 4) wraps to 16.
    extensionJson = writeMeshOptExtension(
        4, /* byteStride */
        (int64_t(1) << 62) + 4 /* count */);
  }

  SUBCASE("count times byteStride is just above int64 max") {
    extensionJson = writeMeshOptExtension(
        4, /* byteStride */
        int64Max / 4 + 1 /* count */);
  }

  SUBCASE("count is zero") {
    extensionJson = writeMeshOptExtension(
        4, /* byteStride */
        0 /* count */);
  }
  SUBCASE("count is negative") {
    extensionJson = writeMeshOptExtension(
        4, /* byteStride */
        -1 /* count */);
  }

  SUBCASE("byteStride is zero") {
    extensionJson = writeMeshOptExtension(
        0, /* byteStride */
        8 /* count */);
  }

  SUBCASE("byteStride is negative") {
    extensionJson = writeMeshOptExtension(
        -4, /* byteStride */
        8 /* count */);
  }

  SUBCASE("compressed byteOffset plus byteLength overflows") {
    extensionJson = writeMeshOptExtension(
        -4,       /* byteStride */
        8,        /* count */
        int64Max, /* byteOffset */
        int64Max /* byteLength */);
  }

  GltfReader reader;
  GltfReaderResult result = reader.readGltf(writeMeshOptGltf(extensionJson));

  REQUIRE(result.model);
  CHECK(!result.warnings.empty());

  // The bufferView must be left alone; no decoded buffer is appended.
  CHECK(result.model->buffers.size() == 1);
}

namespace {
std::vector<std::byte> writeQuantizedGltf(
    int64_t count,
    int64_t accessorByteOffset = 0,
    int64_t bufferViewByteOffset = 0,
    int64_t byteStride = 4,
    const std::string& accessorType = "VEC2",
    const std::string& accessorBounds = "") {
  // Little-endian unsigned shorts 1 through 16.
  std::string dataUri = "data:application/octet-stream;base64,"
                        "AQACAAMABAAFAAYABwAIAAkACgALAAwADQAOAA8AEAA=";
  std::string gltf = fmt::format(
      R"(
        {{
          "asset":{{
            "version": "2.0"
            }},
          "extensionsUsed": ["KHR_mesh_quantization"],
          "extensionsRequired": ["KHR_mesh_quantization"],
          "meshes":[
            {{
              "primitives":[
                {{
                  "attributes": {{
                    "POSITION": 0
                  }}
                }}
              ]
            }}
          ],
          "accessors":[
            {{
              "bufferView": 0,
              "byteOffset": {},
              "componentType": 5123,
              "count": {},
              "type": "{}"{}
            }}
          ],
          "buffers":[
            {{
              "byteLength": 32,
              "uri": "{}"
            }}
          ],
          "bufferViews":[
            {{
              "buffer": 0,
              "byteOffset": {},
              "byteLength": 32,
              "byteStride": {}
            }}
          ]
       }})",
      accessorByteOffset,
      count,
      accessorType,
      accessorBounds,
      dataUri,
      bufferViewByteOffset,
      byteStride);
  const std::byte* pStart = reinterpret_cast<const std::byte*>(gltf.data());
  return std::vector<std::byte>(pStart, pStart + gltf.size());
}
} // namespace

TEST_CASE("Rejects malformed KHR_mesh_quantization accessors") {
  constexpr int64_t int64Max = std::numeric_limits<int64_t>::max();
  std::vector<std::byte> gltf;

  SUBCASE("count times byteStride overflows to a small positive value") {
    // The reported count wraps the source length to 8 and output length to 16.
    gltf = writeQuantizedGltf((int64_t(1) << 62) + 2);
  }

  SUBCASE("count times byteStride is just above int64 max") {
    gltf = writeQuantizedGltf(int64Max / 4 + 1);
  }

  SUBCASE("count is zero") { gltf = writeQuantizedGltf(0); }

  SUBCASE("count is negative") { gltf = writeQuantizedGltf(-1); }

  SUBCASE("count exceeds the buffer") { gltf = writeQuantizedGltf(9); }

  SUBCASE("accessor byteOffset is negative") {
    gltf = writeQuantizedGltf(4, -8);
  }

  SUBCASE("bufferView byteOffset is negative") {
    gltf = writeQuantizedGltf(4, 0, -8);
  }

  SUBCASE("the offsets sum beyond int64 max") {
    gltf = writeQuantizedGltf(4, int64Max, int64Max);
  }

  SUBCASE("byteStride is smaller than one element") {
    gltf = writeQuantizedGltf(4, 0, 0, 2);
  }

  GltfReader reader;
  GltfReaderResult result = reader.readGltf(gltf);

  REQUIRE(result.model);
  REQUIRE(result.model->accessors.size() == 1);

  // The accessor must be left quantized and no decoded buffer appended.
  CHECK(
      result.model->accessors[0].componentType ==
      Accessor::ComponentType::UNSIGNED_SHORT);
  CHECK(result.model->buffers.size() == 1);
  CHECK(result.model->bufferViews.size() == 1);
}

TEST_CASE("Dequantizes a well-formed KHR_mesh_quantization accessor") {
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(writeQuantizedGltf(
      3,
      0,
      0,
      8,
      "VEC3",
      ",\"min\":[1,2,3],\"max\":[9,10,11]"));

  REQUIRE(result.model);
  REQUIRE(result.model->accessors.size() == 1);
  CHECK(
      result.model->accessors[0].componentType ==
      Accessor::ComponentType::FLOAT);
  REQUIRE(result.model->buffers.size() == 2);
  CHECK(result.model->buffers[1].cesium.data.size() == 3 * 3 * sizeof(float));

  AccessorView<glm::vec3> positions(*result.model, 0);
  REQUIRE(positions.status() == AccessorViewStatus::Valid);
  REQUIRE(positions.size() == 3);
  CHECK(positions[0] == glm::vec3(1.0f, 2.0f, 3.0f));
  CHECK(positions[1] == glm::vec3(5.0f, 6.0f, 7.0f));
  CHECK(positions[2] == glm::vec3(9.0f, 10.0f, 11.0f));
}

TEST_CASE("Read TriangleWithoutIndices") {
  std::filesystem::path gltfFile = CesiumGltfReader_TEST_DATA_DIR;
  gltfFile /=
      "TriangleWithoutIndices/glTF-Embedded/TriangleWithoutIndices.gltf";
  std::vector<std::byte> data = readFile(gltfFile);
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(data);
  REQUIRE(result.model);

  const Model& model = result.model.value();
  REQUIRE(model.meshes.size() == 1);
  REQUIRE(model.meshes[0].primitives.size() == 1);
  REQUIRE(model.meshes[0].primitives[0].attributes.size() == 1);
  REQUIRE(model.meshes[0].primitives[0].attributes.begin()->second == 0);

  AccessorView<glm::vec3> position(model, 0);
  REQUIRE(position.size() == 3);
  CHECK(position[0] == glm::vec3(0.0, 0.0, 0.0));
  CHECK(position[1] == glm::vec3(1.0, 0.0, 0.0));
  CHECK(position[2] == glm::vec3(0.0, 1.0, 0.0));
}

TEST_CASE("Read TriangleWithPaddingInGlbBin") {
  std::filesystem::path glbFile = CesiumGltfReader_TEST_DATA_DIR;
  glbFile /= "TriangleWithPaddingInGlbBin/TriangleWithPaddingInGlbBin.glb";
  std::vector<std::byte> data = readFile(glbFile);
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(data);
  REQUIRE(result.model);
  REQUIRE(result.warnings.size() == 1);
}

TEST_CASE("Read BENTLEY_materials_line_style") {
  std::filesystem::path gltfFile = CesiumGltfReader_TEST_DATA_DIR;
  gltfFile /= "StyledLines/BENTLEY_materials_line_style.gltf";

  std::vector<std::byte> data = readFile(gltfFile);
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(data);
  REQUIRE(result.model);

  const Model& model = result.model.value();
  REQUIRE_EQ(model.meshes.size(), 1);

  REQUIRE_EQ(model.meshes[0].primitives.size(), 1);

  const CesiumGltf::MeshPrimitive& primitive = model.meshes[0].primitives[0];
  CHECK(primitive.hasExtension<ExtensionExtMeshPrimitiveEdgeVisibility>());

  const CesiumGltf::Material* pMaterial =
      model.getSafe(&model.materials, primitive.material);
  REQUIRE(pMaterial);

  const auto* pLineStyleExtension =
      pMaterial->getExtension<ExtensionMaterialBentleyMaterialsLineStyle>();
  REQUIRE(pLineStyleExtension);
  CHECK_EQ(pLineStyleExtension->width, 5);
  CHECK_EQ(pLineStyleExtension->pattern, 61680);
}

TEST_CASE("Read BENTLEY_materials_point_style") {
  std::filesystem::path gltfFile = CesiumGltfReader_TEST_DATA_DIR;
  gltfFile /= "StyledPoints/BENTLEY_materials_point_style.gltf";
  std::vector<std::byte> data = readFile(gltfFile);
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(data);
  REQUIRE(result.model);

  const Model& model = result.model.value();
  REQUIRE_EQ(model.meshes.size(), 1);
  REQUIRE_EQ(model.meshes[0].primitives.size(), 4);

  std::vector<int64_t> expectedDiameters{5, 8, 14, 10};
  for (size_t i = 0; i < 4; i++) {
    const CesiumGltf::MeshPrimitive& primitive = model.meshes[0].primitives[i];
    REQUIRE_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::POINTS);

    const CesiumGltf::Material* pMaterial =
        model.getSafe(&model.materials, primitive.material);
    REQUIRE(pMaterial);

    const auto* pPointStyleExtension =
        pMaterial->getExtension<ExtensionBentleyMaterialsPointStyle>();
    REQUIRE(pPointStyleExtension);
    CHECK_EQ(pPointStyleExtension->diameter, expectedDiameters[i]);
  }
}

TEST_CASE("Read MeshPrimitiveModes") {
  std::filesystem::path gltfFile = CesiumGltfReader_TEST_DATA_DIR;
  gltfFile /= "MeshPrimitiveModes/MeshPrimitiveModes.gltf";
  std::vector<std::byte> data = readFile(gltfFile);

  GltfReader reader;
  const std::string namePrefix = "mesh with ";

  SUBCASE("as-is") {
    GltfReaderResult result = reader.readGltf(data);
    REQUIRE(result.model);
    const Model& model = result.model.value();

    REQUIRE_EQ(model.meshes.size(), 7);
    for (const CesiumGltf::Mesh& mesh : model.meshes) {
      REQUIRE_EQ(mesh.primitives.size(), 1);

      std::string modeName = mesh.name.substr(namePrefix.size());

      if (modeName == "POINTS") {
        CHECK_EQ(
            mesh.primitives[0].mode,
            CesiumGltf::MeshPrimitive::Mode::POINTS);
      } else if (modeName == "LINES") {
        CHECK_EQ(
            mesh.primitives[0].mode,
            CesiumGltf::MeshPrimitive::Mode::LINES);
      } else if (modeName == "LINE_LOOP") {
        CHECK_EQ(
            mesh.primitives[0].mode,
            CesiumGltf::MeshPrimitive::Mode::LINE_LOOP);
      } else if (modeName == "LINE_STRIP") {
        CHECK_EQ(
            mesh.primitives[0].mode,
            CesiumGltf::MeshPrimitive::Mode::LINE_STRIP);
      } else if (modeName == "TRIANGLES") {
        CHECK_EQ(
            mesh.primitives[0].mode,
            CesiumGltf::MeshPrimitive::Mode::TRIANGLES);
      } else if (modeName == "GL_TRIANGLE_STRIP") {
        CHECK_EQ(
            mesh.primitives[0].mode,
            CesiumGltf::MeshPrimitive::Mode::TRIANGLE_STRIP);
      } else if (modeName == "GL_TRIANGLE_FAN") {
        CHECK_EQ(
            mesh.primitives[0].mode,
            CesiumGltf::MeshPrimitive::Mode::TRIANGLE_FAN);
      }
    }
  }

  SUBCASE("converts line loop") {
    GltfReaderOptions options;
    options.primitiveModeOptions.convertLineLoop = true;

    GltfReaderResult result = reader.readGltf(data, options);
    REQUIRE(result.model);
    const Model& model = result.model.value();
    REQUIRE_EQ(model.meshes.size(), 7);

    auto lineLoopIt = std::find_if(
        model.meshes.begin(),
        model.meshes.end(),
        [&namePrefix](const CesiumGltf::Mesh& mesh) {
          std::string modeName = mesh.name.substr(namePrefix.size());
          return modeName == "LINE_LOOP";
        });

    REQUIRE_NE(lineLoopIt, model.meshes.end());
    REQUIRE_EQ(lineLoopIt->primitives.size(), 1);

    const CesiumGltf::MeshPrimitive& primitive = lineLoopIt->primitives[0];

    CHECK_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::LINES);
    REQUIRE_EQ(primitive.indices, int32_t(model.accessors.size() - 1));

    CesiumGltf::AccessorView<uint16_t> indicesView(model, primitive.indices);
    REQUIRE_EQ(indicesView.status(), CesiumGltf::AccessorViewStatus::Valid);

    std::vector<uint16_t> expected{0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 0};
    REQUIRE_EQ(indicesView.size(), int64_t(expected.size()));
    for (int64_t i = 0; i < indicesView.size(); i++) {
      REQUIRE_EQ(indicesView[i], expected[size_t(i)]);
    }
  }

  SUBCASE("converts line strip") {
    GltfReaderOptions options;
    options.primitiveModeOptions.convertLineStrip = true;

    GltfReaderResult result = reader.readGltf(data, options);
    REQUIRE(result.model);
    const Model& model = result.model.value();
    REQUIRE_EQ(model.meshes.size(), 7);

    auto lineLoopIt = std::find_if(
        model.meshes.begin(),
        model.meshes.end(),
        [&namePrefix](const CesiumGltf::Mesh& mesh) {
          std::string modeName = mesh.name.substr(namePrefix.size());
          return modeName == "LINE_STRIP";
        });

    REQUIRE_NE(lineLoopIt, model.meshes.end());
    REQUIRE_EQ(lineLoopIt->primitives.size(), 1);

    const CesiumGltf::MeshPrimitive& primitive = lineLoopIt->primitives[0];

    CHECK_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::LINES);
    REQUIRE_EQ(primitive.indices, int32_t(model.accessors.size() - 1));

    CesiumGltf::AccessorView<uint16_t> indicesView(model, primitive.indices);
    REQUIRE_EQ(indicesView.status(), CesiumGltf::AccessorViewStatus::Valid);

    std::vector<uint16_t> expected{0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6};
    REQUIRE_EQ(indicesView.size(), int64_t(expected.size()));
    for (int64_t i = 0; i < indicesView.size(); i++) {
      REQUIRE_EQ(indicesView[i], expected[size_t(i)]);
    }
  }

  SUBCASE("converts triangle strip") {
    GltfReaderOptions options;
    options.primitiveModeOptions.convertTriangleStrip = true;

    GltfReaderResult result = reader.readGltf(data, options);
    REQUIRE(result.model);
    const Model& model = result.model.value();
    REQUIRE_EQ(model.meshes.size(), 7);

    auto lineLoopIt = std::find_if(
        model.meshes.begin(),
        model.meshes.end(),
        [&namePrefix](const CesiumGltf::Mesh& mesh) {
          std::string modeName = mesh.name.substr(namePrefix.size());
          return modeName == "GL_TRIANGLE_STRIP";
        });

    REQUIRE_NE(lineLoopIt, model.meshes.end());
    REQUIRE_EQ(lineLoopIt->primitives.size(), 1);

    const CesiumGltf::MeshPrimitive& primitive = lineLoopIt->primitives[0];

    CHECK_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::TRIANGLES);
    REQUIRE_EQ(primitive.indices, int32_t(model.accessors.size() - 1));

    CesiumGltf::AccessorView<uint16_t> indicesView(model, primitive.indices);
    REQUIRE_EQ(indicesView.status(), CesiumGltf::AccessorViewStatus::Valid);

    // clang-format off
    std::vector<uint16_t> expected{
      2, 3, 1,
      4, 1, 3,
      1, 4, 6,
      5, 6, 4};
    // clang-format on
    REQUIRE_EQ(indicesView.size(), int64_t(expected.size()));
    for (int64_t i = 0; i < indicesView.size(); i++) {
      REQUIRE_EQ(indicesView[i], expected[size_t(i)]);
    }
  }

  SUBCASE("converts triangle fan") {
    GltfReaderOptions options;
    options.primitiveModeOptions.convertTriangleFan = true;

    GltfReaderResult result = reader.readGltf(data, options);
    REQUIRE(result.model);
    const Model& model = result.model.value();
    REQUIRE_EQ(model.meshes.size(), 7);

    auto lineLoopIt = std::find_if(
        model.meshes.begin(),
        model.meshes.end(),
        [&namePrefix](const CesiumGltf::Mesh& mesh) {
          std::string modeName = mesh.name.substr(namePrefix.size());
          return modeName == "GL_TRIANGLE_FAN";
        });

    REQUIRE_NE(lineLoopIt, model.meshes.end());
    REQUIRE_EQ(lineLoopIt->primitives.size(), 1);

    const CesiumGltf::MeshPrimitive& primitive = lineLoopIt->primitives[0];

    CHECK_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::TRIANGLES);
    REQUIRE_EQ(primitive.indices, int32_t(model.accessors.size() - 1));

    CesiumGltf::AccessorView<uint16_t> indicesView(model, primitive.indices);
    REQUIRE_EQ(indicesView.status(), CesiumGltf::AccessorViewStatus::Valid);

    // clang-format off
    std::vector<uint16_t> expected{
      0, 1, 2,
      0, 2, 3,
      0, 3, 4,
      0, 4, 5,
      0, 5, 6,
      0, 6, 1};
    // clang-format on
    REQUIRE_EQ(indicesView.size(), int64_t(expected.size()));
    for (int64_t i = 0; i < indicesView.size(); i++) {
      REQUIRE_EQ(indicesView[i], expected[size_t(i)]);
    }
  }
}

namespace {
std::vector<std::byte>
generateBinaryGltf(int32_t primitiveMode, const std::vector<uint8_t>& indices) {
  using namespace std::string_literals;

  constexpr std::string_view jsonTemplate = R"(
    {{
      "accessors": [
        {{
          "bufferView": 0,
          "count": {},
          "componentType": 5121,
          "type": "SCALAR"
        }}
      ],
      "bufferViews": [
        {{
          "buffer": 0,
          "byteLength": {}
        }}
      ],
      "buffers": [
        {{
          "byteLength": {}
        }}
      ],
      "meshes": [
        {{
          "primitives": [
            {{
              "indices": 0,
              "mode": {}
            }}
          ]
        }}
      ]
    }}
  )";

  size_t indexCount = indices.size();
  uint32_t indicesByteLength =
      static_cast<uint32_t>(indexCount * sizeof(uint8_t));
  std::vector<std::byte> binary(indicesByteLength);
  std::memcpy(binary.data(), indices.data(), indicesByteLength);
  if (size_t remainder = binary.size() % 4; remainder > 0) {
    // Align to 4-byte boundary.
    binary.resize(binary.size() + (4 - remainder));
  }

  std::string json = fmt::format(
      jsonTemplate,
      indexCount,
      indicesByteLength,
      indicesByteLength,
      primitiveMode);
  if (size_t remainder = json.size() % 4; remainder > 0) {
    // Align to 4-byte boundary with trailing space characters.
    json.resize(json.size() + (4 - remainder), 0x20);
  }

  // A binary glTF consists of:
  // - a 12-byte header
  // - a JSON chunk (preceded by chunkLength and chunkType)
  // - a binary buffer chunk (preceded by chunkLength and chunkType)
  uint32_t totalSize =
      static_cast<uint32_t>(7 * sizeof(uint32_t) + json.size() + binary.size());

  std::vector<std::byte> result(totalSize);
  uint32_t* pUint32 = reinterpret_cast<uint32_t*>(result.data());
  size_t offset = 0;
  pUint32[offset++] = 0x46546C67; // magic
  pUint32[offset++] = 2;          // glTF version
  pUint32[offset++] = totalSize;  // length

  pUint32[offset++] = static_cast<uint32_t>(json.size()); // chunk length
  pUint32[offset++] = 0x4E4F534A;                         // chunk type (JSON)
  std::memcpy(pUint32 + offset, json.data(), json.size());
  offset += json.size() / 4;

  pUint32[offset++] = static_cast<uint32_t>(binary.size()); // chunk length
  pUint32[offset++] = 0x004E4942;                           // chunk type (BIN)
  std::memcpy(pUint32 + offset, binary.data(), binary.size());

  return result;
}
} // namespace

TEST_CASE("Handles primitive restart during primitive mode conversion") {
  GltfReader reader;

  SUBCASE("for line loop") {
    // clang-format off
    std::vector<uint8_t> indices{
      255,
      0, 1, 2, 3, 255,
      4, 5, 6, 255,
      7, 8, 9, 10, 255};
    // clang-format on
    std::vector<std::byte> file =
        generateBinaryGltf(CesiumGltf::MeshPrimitive::Mode::LINE_LOOP, indices);

    GltfReaderOptions options;
    options.primitiveModeOptions.convertLineLoop = true;

    GltfReaderResult result = reader.readGltf(file, options);
    REQUIRE(result.model);
    const Model& model = result.model.value();

    REQUIRE_EQ(model.meshes.size(), 1);
    REQUIRE_EQ(model.meshes[0].primitives.size(), 1);

    const CesiumGltf::MeshPrimitive& primitive = model.meshes[0].primitives[0];
    CHECK_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::LINES);
    REQUIRE_EQ(primitive.indices, int32_t(model.accessors.size() - 1));

    CesiumGltf::AccessorView<uint8_t> indicesView(model, primitive.indices);
    REQUIRE_EQ(indicesView.status(), CesiumGltf::AccessorViewStatus::Valid);

    // clang-format off
    std::vector<uint8_t> expected{
      0, 1, 1, 2, 2, 3, 3, 0,
      4, 5, 5, 6, 6, 4,
      7, 8, 8, 9, 9, 10, 10, 7};
    // clang-format on
    REQUIRE_EQ(indicesView.size(), int64_t(expected.size()));
    for (int64_t i = 0; i < indicesView.size(); i++) {
      REQUIRE_EQ(indicesView[i], expected[size_t(i)]);
    }
  }

  SUBCASE("for line strip") {
    // clang-format off
    std::vector<uint8_t> indices{
      255,
      0, 1, 2, 3, 255,
      4, 5, 6, 255,
      7, 8, 9, 10, 255};
    // clang-format on
    std::vector<std::byte> file = generateBinaryGltf(
        CesiumGltf::MeshPrimitive::Mode::LINE_STRIP,
        indices);

    GltfReaderOptions options;
    options.primitiveModeOptions.convertLineStrip = true;

    GltfReaderResult result = reader.readGltf(file, options);
    REQUIRE(result.model);
    const Model& model = result.model.value();

    REQUIRE_EQ(model.meshes.size(), 1);
    REQUIRE_EQ(model.meshes[0].primitives.size(), 1);

    const CesiumGltf::MeshPrimitive& primitive = model.meshes[0].primitives[0];
    CHECK_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::LINES);
    REQUIRE_EQ(primitive.indices, int32_t(model.accessors.size() - 1));

    CesiumGltf::AccessorView<uint8_t> indicesView(model, primitive.indices);
    REQUIRE_EQ(indicesView.status(), CesiumGltf::AccessorViewStatus::Valid);

    // clang-format off
    std::vector<uint8_t> expected{
      0, 1, 1, 2, 2, 3,
      4, 5, 5, 6,
      7, 8, 8, 9, 9, 10};
    // clang-format on
    REQUIRE_EQ(indicesView.size(), int64_t(expected.size()));
    for (int64_t i = 0; i < indicesView.size(); i++) {
      REQUIRE_EQ(indicesView[i], expected[size_t(i)]);
    }
  }

  SUBCASE("for triangle strip") {
    // clang-format off
    std::vector<uint8_t> indices{
      255,
      0, 1, 2, 3, 255,
      4, 5, 6, 255,
      7, 8, 9, 10, 255};
    // clang-format on
    std::vector<std::byte> file = generateBinaryGltf(
        CesiumGltf::MeshPrimitive::Mode::TRIANGLE_STRIP,
        indices);

    GltfReaderOptions options;
    options.primitiveModeOptions.convertTriangleStrip = true;

    GltfReaderResult result = reader.readGltf(file, options);
    REQUIRE(result.model);
    const Model& model = result.model.value();

    REQUIRE_EQ(model.meshes.size(), 1);
    REQUIRE_EQ(model.meshes[0].primitives.size(), 1);

    const CesiumGltf::MeshPrimitive& primitive = model.meshes[0].primitives[0];
    CHECK_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::TRIANGLES);
    REQUIRE_EQ(primitive.indices, int32_t(model.accessors.size() - 1));

    CesiumGltf::AccessorView<uint8_t> indicesView(model, primitive.indices);
    REQUIRE_EQ(indicesView.status(), CesiumGltf::AccessorViewStatus::Valid);

    // clang-format off
    std::vector<uint8_t> expected{
      0, 1, 2, 3, 2, 1,
      4, 5, 6,
      7, 8, 9, 10, 9, 8};
    // clang-format on
    REQUIRE_EQ(indicesView.size(), int64_t(expected.size()));
    for (int64_t i = 0; i < indicesView.size(); i++) {
      REQUIRE_EQ(indicesView[i], expected[size_t(i)]);
    }
  }

  SUBCASE("for triangle fan") {
    // clang-format off
    std::vector<uint8_t> indices{
      255,
      0, 1, 2, 3, 255,
      4, 5, 6, 255,
      7, 8, 9, 10, 255};
    // clang-format on
    std::vector<std::byte> file = generateBinaryGltf(
        CesiumGltf::MeshPrimitive::Mode::TRIANGLE_FAN,
        indices);

    GltfReaderOptions options;
    options.primitiveModeOptions.convertTriangleFan = true;

    GltfReaderResult result = reader.readGltf(file, options);
    REQUIRE(result.model);
    const Model& model = result.model.value();

    REQUIRE_EQ(model.meshes.size(), 1);
    REQUIRE_EQ(model.meshes[0].primitives.size(), 1);

    const CesiumGltf::MeshPrimitive& primitive = model.meshes[0].primitives[0];
    CHECK_EQ(primitive.mode, CesiumGltf::MeshPrimitive::Mode::TRIANGLES);
    REQUIRE_EQ(primitive.indices, int32_t(model.accessors.size() - 1));

    CesiumGltf::AccessorView<uint8_t> indicesView(model, primitive.indices);
    REQUIRE_EQ(indicesView.status(), CesiumGltf::AccessorViewStatus::Valid);

    // clang-format off
    std::vector<uint8_t> expected{
      0, 1, 2, 0, 2, 3,
      4, 5, 6,
      7, 8, 9, 7, 9, 10};
    // clang-format on
    REQUIRE_EQ(indicesView.size(), int64_t(expected.size()));
    for (int64_t i = 0; i < indicesView.size(); i++) {
      REQUIRE_EQ(indicesView[i], expected[size_t(i)]);
    }
  }
}

TEST_CASE("Reads KHR_lights_punctual") {
  std::filesystem::path gltfFile = CesiumGltfReader_TEST_DATA_DIR;
  gltfFile /= "Lights/lights.gltf";
  std::vector<std::byte> data = readFile(gltfFile);
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(data);
  REQUIRE(result.model);
  const Model& model = result.model.value();

  const ExtensionModelKhrLightsPunctual* pModelLights =
      model.getExtension<ExtensionModelKhrLightsPunctual>();
  REQUIRE(pModelLights);
  REQUIRE_EQ(pModelLights->lights.size(), 3);

  const Light& light0 = pModelLights->lights[0];
  CHECK_EQ(light0.type, Light::Type::directional);
  CHECK_EQ(light0.color, std::vector<double>{1.0, 0.9, 0.7});
  CHECK_EQ(light0.intensity, 3.0);
  CHECK(!light0.spot);

  const Light& light1 = pModelLights->lights[1];
  CHECK_EQ(light1.type, Light::Type::point);
  CHECK_EQ(light1.color, std::vector<double>{1.0, 0.0, 0.0});
  CHECK_EQ(light1.intensity, 20.0);
  CHECK(!light1.spot);

  const Light& light2 = pModelLights->lights[2];
  CHECK_EQ(light2.type, Light::Type::spot);
  CHECK_EQ(light2.color, std::vector<double>{0.3, 0.7, 1.0});
  CHECK_EQ(light2.intensity, 40.0);

  CHECK(light2.spot);
  CHECK(CesiumUtility::Math::equalsEpsilon(
      light2.spot->innerConeAngle,
      0.785398163397448,
      CesiumUtility::Math::Epsilon6));
  CHECK(CesiumUtility::Math::equalsEpsilon(
      light2.spot->outerConeAngle,
      1.57079632679,
      CesiumUtility::Math::Epsilon6));

  REQUIRE_EQ(model.nodes.size(), 4);

  const Node& node0 = model.nodes[0];
  CHECK(node0.hasExtension<ExtensionNodeKhrLightsPunctual>());
  CHECK_EQ(node0.getExtension<ExtensionNodeKhrLightsPunctual>()->light, 1);

  const Node& node1 = model.nodes[1];
  CHECK(node1.hasExtension<ExtensionNodeKhrLightsPunctual>());
  CHECK_EQ(node1.getExtension<ExtensionNodeKhrLightsPunctual>()->light, 0);

  const Node& node2 = model.nodes[2];
  CHECK(node2.hasExtension<ExtensionNodeKhrLightsPunctual>());
  CHECK_EQ(node2.getExtension<ExtensionNodeKhrLightsPunctual>()->light, 2);
}

TEST_CASE("Nested extras deserializes properly") {
  const std::string s = R"(
    {
        "asset" : {
            "version" : "1.1"
        },
        "extras": {
            "A": "Hello World",
            "B": 1234567,
            "C": {
                "C1": {},
                "C2": [1,2,3,4,5]
            }
        }
    }
  )";

  GltfReader reader;
  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()));

  REQUIRE(result.errors.empty());
  REQUIRE(result.model.has_value());

  Model& model = result.model.value();
  auto cit = model.extras.find("C");
  REQUIRE(cit != model.extras.end());

  JsonValue* pC2 = cit->second.getValuePtrForKey("C2");
  REQUIRE(pC2 != nullptr);

  CHECK(pC2->isArray());
  std::vector<JsonValue>& array = std::get<std::vector<JsonValue>>(pC2->value);
  CHECK(array.size() == 5);
  CHECK(array[0].getSafeNumber<double>() == 1.0);
  CHECK(array[1].getSafeNumber<std::uint64_t>() == 2);
  CHECK(array[2].getSafeNumber<std::uint8_t>() == 3);
  CHECK(array[3].getSafeNumber<std::int16_t>() == 4);
  CHECK(array[4].getSafeNumber<std::int32_t>() == 5);
}

TEST_CASE("Can deserialize KHR_draco_mesh_compression") {
  const std::string s = R"(
    {
      "asset": {
        "version": "2.0"
      },
      "meshes": [
        {
          "primitives": [
            {
              "extensions": {
                "KHR_draco_mesh_compression": {
                  "bufferView": 1,
                  "attributes": {
                    "POSITION": 0
                  }
                }
              }
            }
          ]
        }
      ]
    }
  )";

  GltfReaderOptions options;
  options.decodeDraco = false;

  GltfReader reader;
  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);

  REQUIRE(result.errors.empty());
  REQUIRE(result.model.has_value());

  Model& model = result.model.value();
  REQUIRE(model.meshes.size() == 1);
  REQUIRE(model.meshes[0].primitives.size() == 1);

  MeshPrimitive& primitive = model.meshes[0].primitives[0];
  ExtensionKhrDracoMeshCompression* pDraco =
      primitive.getExtension<ExtensionKhrDracoMeshCompression>();
  REQUIRE(pDraco);

  CHECK(pDraco->bufferView == 1);
  CHECK(pDraco->attributes.size() == 1);

  REQUIRE(pDraco->attributes.find("POSITION") != pDraco->attributes.end());
  CHECK(pDraco->attributes.find("POSITION")->second == 0);

  // Repeat test but this time the extension should be deserialized as a
  // JsonValue.
  reader.getOptions().setExtensionState(
      "KHR_draco_mesh_compression",
      CesiumJsonReader::ExtensionState::JsonOnly);

  GltfReaderResult result2 = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);

  REQUIRE(result2.errors.empty());
  REQUIRE(result2.model.has_value());

  Model& model2 = result2.model.value();
  REQUIRE(model2.meshes.size() == 1);
  REQUIRE(model2.meshes[0].primitives.size() == 1);

  MeshPrimitive& primitive2 = model2.meshes[0].primitives[0];
  JsonValue* pDraco2 =
      primitive2.getGenericExtension("KHR_draco_mesh_compression");
  REQUIRE(pDraco2);

  REQUIRE(pDraco2->getValuePtrForKey("bufferView"));
  CHECK(
      pDraco2->getValuePtrForKey("bufferView")
          ->getSafeNumberOrDefault<int64_t>(0) == 1);

  REQUIRE(pDraco2->getValuePtrForKey("attributes"));
  REQUIRE(pDraco2->getValuePtrForKey("attributes")->isObject());
  REQUIRE(
      pDraco2->getValuePtrForKey("attributes")->getValuePtrForKey("POSITION"));
  REQUIRE(
      pDraco2->getValuePtrForKey("attributes")
          ->getValuePtrForKey("POSITION")
          ->getSafeNumberOrDefault<int64_t>(1) == 0);

  // Repeat test but this time the extension should not be deserialized at
  // all.
  reader.getOptions().setExtensionState(
      "KHR_draco_mesh_compression",
      CesiumJsonReader::ExtensionState::Disabled);

  GltfReaderResult result3 = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);

  REQUIRE(result3.errors.empty());
  REQUIRE(result3.model.has_value());

  Model& model3 = result3.model.value();
  REQUIRE(model3.meshes.size() == 1);
  REQUIRE(model3.meshes[0].primitives.size() == 1);

  MeshPrimitive& primitive3 = model3.meshes[0].primitives[0];

  REQUIRE(!primitive3.getGenericExtension("KHR_draco_mesh_compression"));
  REQUIRE(!primitive3.getExtension<ExtensionKhrDracoMeshCompression>());
}

namespace {
// Builds a model with a single primitive whose POSITION attribute is
// Draco-compressed, reusing the compressed bitstream from the CesiumMilkTruck
// test data. In that bitstream, POSITION has unique ID 1 and three
// components.
GltfReaderResult createDracoModel(const std::string& positionType) {
  GltfReaderResult result;
  Model& model = result.model.emplace();

  Buffer& buffer = model.buffers.emplace_back();
  buffer.cesium.data = readFile(
      std::filesystem::path(CesiumGltfReader_TEST_DATA_DIR) /
      "DracoCompressed" / "0.bin");
  buffer.byteLength = int64_t(buffer.cesium.data.size());

  BufferView& bufferView = model.bufferViews.emplace_back();
  bufferView.buffer = 0;
  bufferView.byteOffset = 1240;
  bufferView.byteLength = 7871;

  Accessor& accessor = model.accessors.emplace_back();
  accessor.componentType = Accessor::ComponentType::FLOAT;
  accessor.type = positionType;
  accessor.count = 1856;

  MeshPrimitive& primitive =
      model.meshes.emplace_back().primitives.emplace_back();
  primitive.attributes["POSITION"] = 0;

  ExtensionKhrDracoMeshCompression& draco =
      primitive.addExtension<ExtensionKhrDracoMeshCompression>();
  draco.bufferView = 0;
  draco.attributes["POSITION"] = 1;

  model.addExtensionRequired(ExtensionKhrDracoMeshCompression::ExtensionName);

  return result;
}

bool hasWarningContaining(
    const GltfReaderResult& result,
    const std::string& text) {
  for (const std::string& warning : result.warnings) {
    if (warning.find(text) != std::string::npos) {
      return true;
    }
  }
  return false;
}
} // namespace

TEST_CASE("Decodes a Draco attribute with more components than its accessor") {
  GltfReader reader;
  GltfReaderOptions options;

  GltfReaderResult expected = createDracoModel(Accessor::Type::VEC3);
  reader.postprocessGltf(expected, options);
  REQUIRE(expected.model);

  AccessorView<glm::vec3> expectedView(*expected.model, 0);
  REQUIRE(expectedView.status() == AccessorViewStatus::Valid);

  GltfReaderResult result = createDracoModel(Accessor::Type::VEC2);
  reader.postprocessGltf(result, options);
  REQUIRE(result.model);
  CHECK(hasWarningContaining(result, "components, but its accessor has"));

  // The extra component must be dropped rather than written past the end of
  // the buffer that was sized for the accessor.
  const Buffer& decoded = result.model->buffers.back();
  CHECK(size_t(decoded.byteLength) == decoded.cesium.data.size());
  CHECK(decoded.byteLength == expectedView.size() * 2 * 4);

  AccessorView<glm::vec2> view(*result.model, 0);
  REQUIRE(view.status() == AccessorViewStatus::Valid);
  REQUIRE(view.size() == expectedView.size());
  for (int64_t i = 0; i < view.size(); ++i) {
    CHECK(view[i].x == expectedView[i].x);
    CHECK(view[i].y == expectedView[i].y);
  }
}

TEST_CASE("Decodes a Draco attribute with fewer components than its accessor") {
  GltfReader reader;
  GltfReaderOptions options;

  GltfReaderResult expected = createDracoModel(Accessor::Type::VEC3);
  reader.postprocessGltf(expected, options);
  REQUIRE(expected.model);

  AccessorView<glm::vec3> expectedView(*expected.model, 0);
  REQUIRE(expectedView.status() == AccessorViewStatus::Valid);

  GltfReaderResult result = createDracoModel(Accessor::Type::VEC4);
  reader.postprocessGltf(result, options);
  REQUIRE(result.model);
  CHECK(hasWarningContaining(result, "components, but its accessor has"));

  // The buffer must be sized for the accessor's four components, and the
  // component Draco does not store must be zero-filled rather than left as
  // overlapping or uninitialized data.
  const Buffer& decoded = result.model->buffers.back();
  CHECK(size_t(decoded.byteLength) == decoded.cesium.data.size());
  CHECK(decoded.byteLength == expectedView.size() * 4 * 4);

  AccessorView<glm::vec4> view(*result.model, 0);
  REQUIRE(view.status() == AccessorViewStatus::Valid);
  REQUIRE(view.size() == expectedView.size());
  for (int64_t i = 0; i < view.size(); ++i) {
    CHECK(view[i].x == expectedView[i].x);
    CHECK(view[i].y == expectedView[i].y);
    CHECK(view[i].z == expectedView[i].z);
    CHECK(view[i].w == 0.0f);
  }
}

TEST_CASE("Rejects a Draco bufferView whose byte range overflows") {
  GltfReader reader;
  GltfReaderOptions options;

  GltfReaderResult result = createDracoModel(Accessor::Type::VEC3);
  BufferView& bufferView = result.model->bufferViews[0];
  bufferView.byteOffset = std::numeric_limits<int64_t>::max() - 1000;
  bufferView.byteLength = 2000;

  reader.postprocessGltf(result, options);

  REQUIRE(result.model);
  CHECK(hasWarningContaining(result, "extends beyond its buffer"));
  CHECK(result.model->accessors[0].bufferView == -1);
}

TEST_CASE("Extensions deserialize to JsonVaue iff "
          "a default extension is registered") {
  const std::string s = R"(
    {
        "asset" : {
            "version" : "2.0"
        },
        "extensions": {
            "A": {
              "test": "Hello World"
            },
            "B": {
              "another": "Goodbye World"
            }
        }
    }
  )";

  GltfReaderOptions options;
  GltfReader reader;
  GltfReaderResult withCustomExtModel = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);

  REQUIRE(withCustomExtModel.errors.empty());
  REQUIRE(withCustomExtModel.model.has_value());

  REQUIRE(withCustomExtModel.model->extensions.size() == 2);

  JsonValue* pA = withCustomExtModel.model->getGenericExtension("A");
  JsonValue* pB = withCustomExtModel.model->getGenericExtension("B");
  REQUIRE(pA != nullptr);
  REQUIRE(pB != nullptr);

  REQUIRE(pA->getValuePtrForKey("test"));
  REQUIRE(
      pA->getValuePtrForKey("test")->getStringOrDefault("") == "Hello World");

  REQUIRE(pB->getValuePtrForKey("another"));
  REQUIRE(
      pB->getValuePtrForKey("another")->getStringOrDefault("") ==
      "Goodbye World");

  // Repeat test but this time the extension should be skipped.
  reader.getOptions().setExtensionState(
      "A",
      CesiumJsonReader::ExtensionState::Disabled);
  reader.getOptions().setExtensionState(
      "B",
      CesiumJsonReader::ExtensionState::Disabled);

  GltfReaderResult withoutCustomExt = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);

  auto& zeroExtensions = withoutCustomExt.model->extensions;
  REQUIRE(zeroExtensions.empty());
}

TEST_CASE("Unknown MIME types are handled") {
  const std::string s = R"(
    {
        "asset" : {
            "version" : "2.0"
        },
        "images": [
            {
              "mimeType" : "image/webp"
            }
        ]
    }
  )";

  GltfReaderOptions options;
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);

  // Note: The result.errors will not be empty,
  // because no images could be read.
  REQUIRE(result.model.has_value());
}

TEST_CASE("Can parse doubles with no fractions as integers") {
  std::string s = R"(
    {
      "accessors": [
        {
          "count": 4.0,
          "componentType": 5121.0
        }
      ]
    }
  )";

  GltfReaderOptions options;
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);

  CHECK(result.warnings.empty());
  Model& model = result.model.value();
  CHECK(model.accessors[0].count == 4);
  CHECK(
      model.accessors[0].componentType ==
      Accessor::ComponentType::UNSIGNED_BYTE);
  s = R"(
    {
      "accessors": [
        {
          "count": 4.0,
          "componentType": 5121.1
        }
      ]
    }
  )";
  result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);
  CHECK(!result.warnings.empty());

  // The largest double below 2^63 is representable as int64 and must parse.
  s = R"(
    {
      "accessors": [
        {
          "count": 9223372036854774784.0,
          "componentType": 5121
        }
      ]
    }
  )";
  result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);
  CHECK(result.warnings.empty());
  CHECK(result.model.value().accessors[0].count == 9223372036854774784LL);
}

TEST_CASE("Rejects doubles that cannot be represented as integers") {
  GltfReaderOptions options;
  GltfReader reader;

  // A double literal with no fractional part but a magnitude outside the
  // range of the target integer type must also be rejected, rather than
  // being cast to a garbage value.
  std::string s = R"(
    {
      "accessors": [
        {
          "count": 1e20,
          "componentType": 5121
        }
      ]
    }
  )";
  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);
  CHECK(!result.warnings.empty());
  CHECK(result.model.value().accessors[0].count == 0);

  // 2^63 is the first invalid value for a 64-bit signed count, and it is
  // exactly what static_cast<double>(int64 max) rounds up to, so it must be
  // rejected rather than slipping past a rounded bound.
  s = R"(
    {
      "accessors": [
        {
          "count": 9223372036854775808.0,
          "componentType": 5121
        }
      ]
    }
  )";
  result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);
  CHECK(!result.warnings.empty());
  CHECK(result.model.value().accessors[0].count == 0);
}

TEST_CASE("Test KTX2") {
  std::filesystem::path gltfFile = CesiumGltfReader_TEST_DATA_DIR;
  gltfFile /= "CesiumBalloon/CesiumBalloonKTX2Hacky.glb";
  std::vector<std::byte> data = readFile(gltfFile.string());
  CesiumGltfReader::GltfReader reader;
  GltfReaderResult result = reader.readGltf(data);
  REQUIRE(result.model);

  const Model& model = result.model.value();
  REQUIRE(model.meshes.size() == 1);
}

TEST_CASE("Can apply RTC CENTER if model uses Cesium RTC extension") {
  const std::string s = R"(
    {
      "extensions": {
          "CESIUM_RTC": {
              "center": [6378137.0, 0.0, 0.0]
          }
      }
    }
  )";

  GltfReaderOptions options;
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);
  REQUIRE(result.model.has_value());
  Model& model = result.model.value();
  const ExtensionCesiumRTC* cesiumRTC =
      model.getExtension<ExtensionCesiumRTC>();
  REQUIRE(cesiumRTC);
  std::vector<double> rtcCenter = {6378137.0, 0.0, 0.0};
  CHECK(cesiumRTC->center == rtcCenter);
}

TEST_CASE("Can read unknown properties from a glTF") {
  const std::string s = R"(
    {
      "someUnknownProperty": "test",
      "asset": {
        "unknownInsideKnown": "this works too"
      }
    }
  )";

  GltfReaderOptions options;
  GltfReader reader;

  reader.getOptions().setCaptureUnknownProperties(true);

  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);
  REQUIRE(result.model.has_value());

  auto unknownIt1 = result.model->unknownProperties.find("someUnknownProperty");
  REQUIRE(unknownIt1 != result.model->unknownProperties.end());
  CHECK(unknownIt1->second.getStringOrDefault("") == "test");

  auto unknownIt2 =
      result.model->asset.unknownProperties.find("unknownInsideKnown");
  REQUIRE(unknownIt2 != result.model->asset.unknownProperties.end());
  CHECK(unknownIt2->second.getStringOrDefault("") == "this works too");
}

TEST_CASE("Ignores unknown properties if requested") {
  const std::string s = R"(
    {
      "someUnknownProperty": "test",
      "asset": {
        "unknownInsideKnown": "this works too"
      }
    }
  )";

  GltfReaderOptions options;
  GltfReader reader;

  reader.getOptions().setCaptureUnknownProperties(false);

  GltfReaderResult result = reader.readGltf(
      std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
      options);
  REQUIRE(result.model.has_value());
  CHECK(result.model->unknownProperties.empty());
  CHECK(result.model->asset.unknownProperties.empty());
}

TEST_CASE("Decodes images with data uris") {
  GltfReader reader;
  GltfReaderResult result = reader.readGltf(readFile(
      CesiumGltfReader_TEST_DATA_DIR +
      std::string("/BoxTextured/BoxTextured.gltf")));

  REQUIRE(result.warnings.empty());
  REQUIRE(result.errors.empty());

  const Model& model = result.model.value();

  REQUIRE(model.images.size() == 1);

  const ImageAsset& image = *model.images.front().pAsset;

  CHECK(image.width == 256);
  CHECK(image.height == 256);
  CHECK(!image.pixelData.empty());

  REQUIRE(model.buffers.size() == 1);

  const Buffer& buffer = model.buffers.front();
  CHECK(buffer.byteLength >= 0);
  CHECK(size_t(buffer.byteLength) == buffer.cesium.data.size());
}

TEST_CASE("Decode buffer with data URI whose length does match the buffer's "
          "byteLength") {
  std::vector<std::byte> gltfBytes = readFile(
      CesiumGltfReader_TEST_DATA_DIR +
      std::string("/BoxTextured/BoxTextured.gltf"));
  std::string gltfString(
      reinterpret_cast<const char*>(gltfBytes.data()),
      gltfBytes.size());

  // Make the byteLength incorrect
  constexpr std::string_view toReplace = "\"byteLength\": 840";
  gltfString.replace(
      gltfString.find(toReplace),
      toReplace.size(),
      "\"byteLength\": 1");

  GltfReader reader;
  GltfReaderResult result = reader.readGltf(std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(gltfString.data()),
      gltfString.size()));

  REQUIRE(result.errors.empty());
  REQUIRE(result.warnings.size() == 1);

  const Model& model = result.model.value();
  REQUIRE(model.buffers.size() == 1);

  const Buffer& buffer = model.buffers.front();
  CHECK(buffer.byteLength >= 0);
  CHECK(size_t(buffer.byteLength) == buffer.cesium.data.size());
}

namespace {
struct GltfReaderTestContext : public TestContext<SimpleTaskProcessor> {
private:
  GltfReaderTestContext(const std::string& url_, RequestMap&& requestMap = {})
      : TestContext(std::move(requestMap)), url(url_) {}

public:
  static GltfReaderTestContext createForFile(
      const std::string& subdirectory,
      const std::string& gltfFilename);

  std::string url;
};

/*static*/ GltfReaderTestContext GltfReaderTestContext::createForFile(
    const std::string& subdirectory,
    const std::string& gltfFilename) {
  std::filesystem::path dataDir(CesiumGltfReader_TEST_DATA_DIR);
  std::map<std::string, std::shared_ptr<SimpleAssetRequest>> requestMap;
  for (const auto& entry :
       std::filesystem::recursive_directory_iterator(dataDir / subdirectory)) {
    if (!entry.is_regular_file())
      continue;
    auto pResponse = std::make_unique<SimpleAssetResponse>(
        uint16_t(200),
        "application/binary",
        CesiumAsync::HttpHeaders{},
        readFile(entry.path()));
    std::string uri = "file:///" + StringHelpers::toStringUtf8(
                                       entry.path().generic_u8string());
    auto pRequest = std::make_unique<SimpleAssetRequest>(
        "GET",
        uri,
        CesiumAsync::HttpHeaders{},
        std::move(pResponse));
    requestMap[uri] = std::move(pRequest);
  }

  std::string url = "file:///" + StringHelpers::toStringUtf8(
                                     std::filesystem::directory_entry(
                                         dataDir / subdirectory / gltfFilename)
                                         .path()
                                         .generic_u8string());

  return GltfReaderTestContext(url, std::move(requestMap));
}
} // namespace

TEST_CASE("GltfReader::readGltfAndExternalData") {
  auto context = GltfReaderTestContext::createForFile(
      "BoxTexturedWebp",
      "BoxTexturedWebp.gltf");
  using namespace std::string_literals;

  std::string s = R"(
    {
      "accessors": [
        {
          "count": 4,
          "componentType": 5121,
          "type": "VEC2",
          "max": [
            1,
            2.2,
            3.3
          ],
          "min": [
            0,
            -1.2
          ]
        }
      ],
      "meshes": [
        {
          "primitives": [
            {
              "attributes": {
                "POSITION": 0
              }
            }
          ]
        }
      ],
      "buffers": [
        {
          "byteLength": 840,
          "uri": "BoxTextured0.bin"
        }
      ]
    }
  )";

  GltfReader reader;
  GltfReaderResult result;

  SUBCASE("from binary data") {
    Future<GltfReaderResult> future = reader.readGltfAndExternalData(
        std::span(reinterpret_cast<const std::byte*>(s.c_str()), s.size()),
        context.asyncSystem,
        CesiumAsync::HttpHeaders{},
        context.pAssetAccessor,
        context.url);
    result = waitForFuture(context.asyncSystem, std::move(future));
  }
  SUBCASE("from JSON document") {
    rapidjson::Document document;
    document.Parse(s.c_str());
    REQUIRE_FALSE(document.IsNull());

    Future<GltfReaderResult> future = reader.readGltfAndExternalData(
        document,
        context.asyncSystem,
        CesiumAsync::HttpHeaders{},
        context.pAssetAccessor,
        context.url);
    result = waitForFuture(context.asyncSystem, std::move(future));
  }

  CHECK(result.errors.empty());
  REQUIRE_UNARY(result.model);

  Model& model = *result.model;
  REQUIRE_EQ(model.meshes.size(), 1);
  REQUIRE_EQ(model.meshes[0].primitives.size(), 1);
  CHECK_EQ(model.meshes[0].primitives[0].attributes["POSITION"], 0);

  REQUIRE_EQ(model.buffers.size(), 1);
  REQUIRE_EQ(model.buffers[0].cesium.data.size(), 840);
  REQUIRE_UNARY_FALSE(model.buffers[0].uri);
  CHECK_EQ(model.accessors.size(), 1);
}

TEST_CASE("GltfReader::loadGltf") {
  GltfReaderTestContext context = GltfReaderTestContext::createForFile(
      "DracoCompressed",
      "CesiumMilkTruck.gltf");

  SUBCASE("loads glTF") {
    GltfReader reader{};
    Future<GltfReaderResult> future = reader.loadGltf(
        context.asyncSystem,
        context.url,
        {},
        context.pAssetAccessor);
    GltfReaderResult result =
        waitForFuture(context.asyncSystem, std::move(future));
    REQUIRE(result.model);
    CHECK(result.errors.empty());
    // There will be warnings, because this model has accessors that don't
    // match the Draco-decoded size. It seems to be ambiguous whether this is
    // technically allowed or not. See:
    // https://github.com/KhronosGroup/glTF/issues/1342

    REQUIRE(result.model->images.size() == 1);
    const CesiumGltf::Image& image = result.model->images[0];
    CHECK(image.pAsset->width == 2048);
    CHECK(image.pAsset->height == 2048);
    CHECK(
        image.pAsset->pixelData.size() == static_cast<size_t>(2048 * 2048 * 4));

    CHECK(!result.model->buffers.empty());
    for (const CesiumGltf::Buffer& buffer : result.model->buffers) {
      CHECK(!buffer.cesium.data.empty());
    }
  }

  SUBCASE("does not resolve external images when resolveExternalImages is "
          "false") {
    GltfReaderOptions options;
    options.resolveExternalImages = false;
    GltfReader reader{};
    Future<GltfReaderResult> future = reader.loadGltf(
        context.asyncSystem,
        context.url,
        {},
        context.pAssetAccessor,
        options);
    GltfReaderResult result =
        waitForFuture(context.asyncSystem, std::move(future));
    REQUIRE(result.model);
    CHECK(result.errors.empty());
    // There will be warnings, because this model has accessors that don't
    // match the Draco-decoded size. It seems to be ambiguous whether this is
    // technically allowed or not. See:
    // https://github.com/KhronosGroup/glTF/issues/1342

    REQUIRE(result.model->images.size() == 1);
    const CesiumGltf::Image& image = result.model->images[0];
    CHECK(image.uri.has_value());
    CHECK(!image.pAsset);
  }
}

TEST_CASE("GltfReader::postprocessGltf") {
  GltfReaderOptions options;
  GltfReader reader;
  GltfReaderResult readerResult;

  SUBCASE("returns immediately if there is no model") {
    reader.postprocessGltf(readerResult, options);
    CHECK(!readerResult.model);
    CHECK(readerResult.errors.empty());
    CHECK(readerResult.warnings.empty());
  }

  SUBCASE("performs requested post processing") {
    options.decodeDataUrls = true;

    Model& model = readerResult.model.emplace();

    Buffer& buffer = model.buffers.emplace_back();
    buffer.uri = "data:;base64,dGVzdA==";
    buffer.byteLength = 4;

    reader.postprocessGltf(readerResult, options);

    CHECK(readerResult.errors.empty());
    CHECK(readerResult.warnings.empty());
    REQUIRE(readerResult.model);

    REQUIRE(readerResult.model->buffers.size() == 1);

    std::vector<std::byte>& data = readerResult.model->buffers[0].cesium.data;
    std::string s(
        reinterpret_cast<char*>(data.data()),
        reinterpret_cast<char*>(data.data()) + data.size());
    CHECK(s == "test");
  }
}

TEST_CASE("SPZ decoding works properly") {
  SUBCASE("Basic model with one vertex no spherical harmonics") {
    GltfReader reader;
    GltfReaderResult result = reader.readGltf(readFile(
        std::filesystem::path(CesiumGltfReader_TEST_DATA_DIR) / "SpzSplat" /
        "basic.glb"));
    REQUIRE(result.model);
    const Model& model = result.model.value();

    REQUIRE(model.meshes.size() == 1);
    REQUIRE(model.meshes[0].primitives.size() == 1);

    const std::unordered_map<std::string, int32_t>& attributes =
        model.meshes[0].primitives[0].attributes;

    CHECK(attributes.size() == 6);

    REQUIRE(attributes.contains("POSITION"));
    AccessorView<glm::vec3> positionView(model, attributes.at("POSITION"));
    REQUIRE(positionView.status() == AccessorViewStatus::Valid);
    REQUIRE(positionView.size() == 1);
    CHECK(positionView[0] == glm::vec3(1.0, 2.0, 3.0));
    Accessor positionAccessor =
        Model::getSafe(model.accessors, attributes.at("POSITION"));
    CHECK(positionAccessor.type == Accessor::Type::VEC3);
    CHECK(positionAccessor.min[0] == 1.0);
    CHECK(positionAccessor.max[0] == 1.0);
    CHECK(positionAccessor.min[1] == 2.0);
    CHECK(positionAccessor.max[1] == 2.0);
    CHECK(positionAccessor.min[2] == 3.0);
    CHECK(positionAccessor.max[2] == 3.0);

    REQUIRE(attributes.contains("COLOR_0"));
    AccessorView<glm::u8vec4> colorView(model, attributes.at("COLOR_0"));
    REQUIRE(colorView.status() == AccessorViewStatus::Valid);
    REQUIRE(colorView.size() == 1);
    CHECK(colorView[0] == glm::u8vec4(145, 164, 181, 128));

    REQUIRE(attributes.contains("KHR_gaussian_splatting:ROTATION"));
    AccessorView<glm::vec4> rotationView(
        model,
        attributes.at("KHR_gaussian_splatting:ROTATION"));
    REQUIRE(rotationView.status() == AccessorViewStatus::Valid);
    REQUIRE(rotationView.size() == 1);
    CHECK(
        rotationView[0] ==
        glm::vec4(0.003921628, -0.709803939, 0.709804058, 0.0));

    REQUIRE(attributes.contains("KHR_gaussian_splatting:SCALE"));
    AccessorView<glm::vec3> scaleView(
        model,
        attributes.at("KHR_gaussian_splatting:SCALE"));
    REQUIRE(scaleView.status() == AccessorViewStatus::Valid);
    REQUIRE(scaleView.size() == 1);
    CHECK(scaleView[0] == glm::vec3(20.085537, 7.38905621, 2.71828175));

    REQUIRE(attributes.contains("KHR_gaussian_splatting:OPACITY"));
    AccessorView<float> opacityView(
        model,
        attributes.at("KHR_gaussian_splatting:OPACITY"));
    REQUIRE(opacityView.status() == AccessorViewStatus::Valid);
    REQUIRE(opacityView.size() == 1);
    CHECK(opacityView[0] == 0.501960814f);

    REQUIRE(attributes.contains("KHR_gaussian_splatting:SH_DEGREE_0_COEF_0"));
    AccessorView<glm::vec3> sh0View(
        model,
        attributes.at("KHR_gaussian_splatting:SH_DEGREE_0_COEF_0"));
    REQUIRE(sh0View.status() == AccessorViewStatus::Valid);
    REQUIRE(sh0View.size() == 1);
    glm::vec3 sh0 = sh0View[0];
    CHECK(sh0 == glm::vec3(0.248366192f, 0.50980407f, 0.745098173f));
  }

  // Test all three flags at once, as they don't conflict with each other.
  SUBCASE("Non-default flags work correctly") {
    GltfReader reader;
    GltfReaderOptions options;
    options.spzDecoderOptions.forceFloatAccessors = true;
    options.spzDecoderOptions.applySigmoidToOpacity = false;
    options.spzDecoderOptions.preserveLogScaleValues = true;
    GltfReaderResult result = reader.readGltf(
        readFile(
            std::filesystem::path(CesiumGltfReader_TEST_DATA_DIR) / "SpzSplat" /
            "basic.glb"),
        options);
    REQUIRE(result.model);
    const Model& model = result.model.value();

    REQUIRE(model.meshes.size() == 1);
    REQUIRE(model.meshes[0].primitives.size() == 1);

    const std::unordered_map<std::string, int32_t>& attributes =
        model.meshes[0].primitives[0].attributes;

    CHECK(attributes.size() == 6);
    REQUIRE(attributes.contains("COLOR_0"));
    AccessorView<glm::vec4> colorView(model, attributes.at("COLOR_0"));
    REQUIRE(colorView.status() == AccessorViewStatus::Valid);
    REQUIRE(colorView.size() == 1);
    glm::vec4 color = colorView[0];
    CHECK(
        color == glm::vec4(0.570062816, 0.643813074, 0.710188270, 0.501960814));

    REQUIRE(attributes.contains("KHR_gaussian_splatting:SCALE"));
    AccessorView<glm::vec3> scaleView(
        model,
        attributes.at("KHR_gaussian_splatting:SCALE"));
    REQUIRE(scaleView.status() == AccessorViewStatus::Valid);
    REQUIRE(scaleView.size() == 1);
    CHECK(
        scaleView[0] ==
        glm::vec3(3.000000003824261, 2.0000000150316017, 0.9999999711365299));

    REQUIRE(attributes.contains("KHR_gaussian_splatting:OPACITY"));
    AccessorView<float> opacityView(
        model,
        attributes.at("KHR_gaussian_splatting:OPACITY"));
    REQUIRE(opacityView.status() == AccessorViewStatus::Valid);
    REQUIRE(opacityView.size() == 1);
    CHECK(opacityView[0] == 0.00784329232f);
  }

  SUBCASE("Spherical harmonics of every degree are read for each splat") {
    // Two splats with shDegree 3. Each splat stores 15 RGB coefficients
    // (3 for degree 1, 5 for degree 2 and 7 for degree 3), and the quantized
    // value of coefficient `j` of splat `i` for channel `c` is
    // `2 + (i * 15 + j) * 8 + c`, so every coefficient is unique.
    GltfReader reader;
    GltfReaderResult result = reader.readGltf(readFile(
        std::filesystem::path(CesiumGltfReader_TEST_DATA_DIR) / "SpzSplat" /
        "sh-degree-3.glb"));
    REQUIRE(result.model);
    const Model& model = result.model.value();

    REQUIRE(model.meshes.size() == 1);
    REQUIRE(model.meshes[0].primitives.size() == 1);

    const std::unordered_map<std::string, int32_t>& attributes =
        model.meshes[0].primitives[0].attributes;

    const int32_t coefficientsPerSplat = 15;
    for (int32_t degree = 1; degree <= 3; ++degree) {
      for (int32_t coeff = 0; coeff < 2 * degree + 1; ++coeff) {
        const std::string name = fmt::format(
            "KHR_gaussian_splatting:SH_DEGREE_{}_COEF_{}",
            degree,
            coeff);
        CAPTURE(name);
        REQUIRE(attributes.contains(name));
        AccessorView<glm::vec3> view(model, attributes.at(name));
        REQUIRE(view.status() == AccessorViewStatus::Valid);
        REQUIRE(view.size() == 2);

        const int32_t j = degree * degree - 1 + coeff;
        for (int32_t i = 0; i < 2; ++i) {
          CAPTURE(i);
          const float quantized =
              static_cast<float>(2 + (i * coefficientsPerSplat + j) * 8);
          const glm::vec3 expected(
              (quantized - 128.0f) / 128.0f,
              (quantized + 1.0f - 128.0f) / 128.0f,
              (quantized + 2.0f - 128.0f) / 128.0f);
          CHECK(view[i] == expected);
        }
      }
    }
  }
}

TEST_CASE("Replaces an illegal Draco indices accessor componentType") {
  GltfReader reader;
  GltfReaderOptions options;

  GltfReaderResult result = createDracoModel(Accessor::Type::VEC3);

  Accessor& indicesAccessor = result.model->accessors.emplace_back();
  indicesAccessor.type = Accessor::Type::SCALAR;

  bool expectWarning = true;
  SUBCASE("unknown componentType") { indicesAccessor.componentType = 9999; }
  SUBCASE("FLOAT componentType") {
    indicesAccessor.componentType = Accessor::ComponentType::FLOAT;
  }
  SUBCASE("signed componentType") {
    indicesAccessor.componentType = Accessor::ComponentType::SHORT;
  }
  SUBCASE("normalized componentType") {
    indicesAccessor.componentType = Accessor::ComponentType::UNSIGNED_SHORT;
    indicesAccessor.normalized = true;
    expectWarning = false;
  }
  SUBCASE("too narrow componentType") {
    indicesAccessor.componentType = Accessor::ComponentType::UNSIGNED_BYTE;
    expectWarning = false;
  }

  const int32_t indicesAccessorIndex =
      static_cast<int32_t>(result.model->accessors.size() - 1);
  result.model->meshes[0].primitives[0].indices = indicesAccessorIndex;

  reader.postprocessGltf(result, options);

  REQUIRE(result.model);
  if (expectWarning) {
    CHECK(hasWarningContaining(result, "not a valid glTF index componentType"));
  }

  // The componentType must end up as a legal glTF index type wide enough for
  // the decoded Draco point count, so the indices buffer is sized and
  // interpreted consistently and the canonical index accessor reader accepts
  // the result.
  const Accessor& fixedAccessor =
      result.model->accessors[static_cast<size_t>(indicesAccessorIndex)];
  CHECK(fixedAccessor.componentType == Accessor::ComponentType::UNSIGNED_SHORT);
  CHECK(fixedAccessor.type == Accessor::Type::SCALAR);
  CHECK(!fixedAccessor.normalized);

  IndexAccessorType indexView = getIndexAccessorView(
      *result.model,
      result.model->meshes[0].primitives[0]);
  const auto* pView = std::get_if<AccessorView<uint16_t>>(&indexView);
  REQUIRE(pView);
  REQUIRE(pView->status() == AccessorViewStatus::Valid);
  CHECK(pView->size() == fixedAccessor.count);
}
