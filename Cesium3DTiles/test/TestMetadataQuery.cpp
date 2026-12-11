#include <Cesium3DTiles/MetadataQuery.h>
#include <CesiumGltf/Class.h>
#include <CesiumGltf/ClassProperty.h>
#include <CesiumGltf/ExtensionExtStructuralMetadata.h>
#include <CesiumGltf/Schema.h>
#include <CesiumUtility/IntrusivePointer.h>
#include <CesiumUtility/JsonValue.h>

#include <doctest/doctest.h>

#include <optional>

using namespace Cesium3DTiles;
using namespace CesiumGltf;
using namespace CesiumUtility;

TEST_CASE("MetadataQuery") {
  SUBCASE("findFirstPropertyWithSemantic") {
    Schema schema;
    Class& classDefinition =
        schema.classes.emplace("someClass", Class()).first->second;

    ClassProperty& classProperty1 =
        classDefinition.properties.emplace("someProperty", ClassProperty())
            .first->second;
    classProperty1.type = ClassProperty::Type::SCALAR;
    classProperty1.componentType = ClassProperty::ComponentType::FLOAT64;

    ClassProperty& classProperty2 =
        classDefinition.properties
            .emplace("somePropertyWithSemantic", ClassProperty())
            .first->second;
    classProperty2.type = ClassProperty::Type::STRING;
    classProperty2.semantic = "SOME_SEMANTIC";

    ExtensionExtStructuralMetadata withoutSemantic;
    withoutSemantic.classProperty = "someClass";
    withoutSemantic.properties.emplace("someProperty", JsonValue(3.0));

    ExtensionExtStructuralMetadata withSemantic = withoutSemantic;
    withSemantic.properties.emplace(
        "somePropertyWithSemantic",
        JsonValue("the value"));

    std::optional<FoundMetadataProperty> foundProperty1 =
        MetadataQuery::findFirstPropertyWithSemantic(
            schema,
            withoutSemantic,
            "SOME_SEMANTIC");
    CHECK_UNARY_FALSE(foundProperty1);

    std::optional<FoundMetadataProperty> foundProperty2 =
        MetadataQuery::findFirstPropertyWithSemantic(
            schema,
            withSemantic,
            "SOME_SEMANTIC");
    REQUIRE_UNARY(foundProperty2);
    CHECK_EQ(foundProperty2->classIdentifier, "someClass");
    CHECK_EQ(&foundProperty2->classDefinition, &classDefinition);
    CHECK_EQ(foundProperty2->propertyIdentifier, "somePropertyWithSemantic");
    CHECK_EQ(&foundProperty2->propertyDefinition, &classProperty2);
    CHECK_EQ(foundProperty2->propertyValue.getStringOrDefault(""), "the value");

    ExtensionExtStructuralMetadata withUnknownClass = withSemantic;
    withUnknownClass.classProperty = "unknownClass";

    std::optional<FoundMetadataProperty> foundProperty3 =
        MetadataQuery::findFirstPropertyWithSemantic(
            schema,
            withUnknownClass,
            "SOME_SEMANTIC");
    CHECK_UNARY_FALSE(foundProperty3);
  }
}
