#include <CesiumGeospatial/Cartographic.h>
#include <CesiumGeospatial/GlobeRectangle.h>
#include <CesiumUtility/Math.h>

#include <glm/common.hpp>
#include <glm/ext/vector_double2.hpp>

#include <optional>
#include <utility>

using namespace CesiumUtility;

namespace CesiumGeospatial {

/*static*/ const GlobeRectangle GlobeRectangle::EMPTY{
    Math::OnePi,
    Math::PiOverTwo,
    -Math::OnePi,
    -Math::PiOverTwo};

/*static*/ const GlobeRectangle GlobeRectangle::MAXIMUM{
    -Math::OnePi,
    -Math::PiOverTwo,
    Math::OnePi,
    Math::PiOverTwo};

Cartographic GlobeRectangle::computeCenter() const noexcept {
  double latitudeCenter = (this->_south + this->_north) * 0.5;

  if (this->_west <= this->_east) {
    // Simple rectangle not crossing the anti-meridian.
    return Cartographic((this->_west + this->_east) * 0.5, latitudeCenter, 0.0);
  } else {
    // Rectangle crosses the anti-meridian.
    double westToAntiMeridian = Math::OnePi - this->_west;
    double antiMeridianToEast = this->_east - -Math::OnePi;
    double total = westToAntiMeridian + antiMeridianToEast;
    if (westToAntiMeridian >= antiMeridianToEast) {
      // Center is in the Eastern hemisphere.
      return Cartographic(
          glm::min(Math::OnePi, this->_west + total * 0.5),
          latitudeCenter,
          0.0);
    } else {
      // Center is in the Western hemisphere.
      return Cartographic(
          glm::max(-Math::OnePi, this->_east - total * 0.5),
          latitudeCenter,
          0.0);
    }
  }
}

bool GlobeRectangle::contains(const Cartographic& cartographic) const noexcept {
  const double latitude = cartographic.latitude;
  if (latitude < this->_south || latitude > this->_north) {
    return false;
  }

  const double longitude = cartographic.longitude;
  if (this->_west <= this->_east) {
    // Simple rectangle not crossing the anti-meridian.
    return longitude >= this->_west && longitude <= this->_east;
  } else {
    // Rectangle crosses the anti-meridian.
    return longitude >= this->_west || longitude <= this->_east;
  }
}

bool GlobeRectangle::isEmpty() const noexcept {
  return this->_south > this->_north;
}

std::optional<GlobeRectangle> GlobeRectangle::computeIntersection(
    const GlobeRectangle& other) const noexcept {
  double rectangleEast = this->_east;
  double rectangleWest = this->_west;

  double otherRectangleEast = other._east;
  double otherRectangleWest = other._west;

  if (rectangleEast < rectangleWest && otherRectangleEast > 0.0) {
    rectangleEast += CesiumUtility::Math::TwoPi;
  } else if (otherRectangleEast < otherRectangleWest && rectangleEast > 0.0) {
    otherRectangleEast += CesiumUtility::Math::TwoPi;
  }

  bool westShiftedFromNegativePi = false;
  if (rectangleEast < rectangleWest && otherRectangleWest < 0.0) {
    westShiftedFromNegativePi =
        otherRectangleWest == -CesiumUtility::Math::OnePi;
    otherRectangleWest += CesiumUtility::Math::TwoPi;
  } else if (otherRectangleEast < otherRectangleWest && rectangleWest < 0.0) {
    westShiftedFromNegativePi = rectangleWest == -CesiumUtility::Math::OnePi;
    rectangleWest += CesiumUtility::Math::TwoPi;
  }

  double west = CesiumUtility::Math::negativePiToPi(
      glm::max(rectangleWest, otherRectangleWest));
  const double east = CesiumUtility::Math::negativePiToPi(
      glm::min(rectangleEast, otherRectangleEast));

  // A west edge of -180 degrees that was shifted by 2*PI to +180 degrees, with
  // an east edge to its west, is really a west edge of -180 degrees. Without
  // this, the intersection of a rectangle that crosses the anti-meridian with
  // one that starts at -180 degrees would be wrongly reported as empty.
  if (westShiftedFromNegativePi && west == CesiumUtility::Math::OnePi &&
      east < west) {
    west = -CesiumUtility::Math::OnePi;
  }

  if ((this->_west < this->_east || other._west < other._east) &&
      east <= west) {
    return std::nullopt;
  }

  const double south = glm::max(this->_south, other._south);
  const double north = glm::min(this->_north, other._north);

  if (south >= north) {
    return std::nullopt;
  }

  return GlobeRectangle(west, south, east, north);
}

GlobeRectangle
GlobeRectangle::computeUnion(const GlobeRectangle& other) const noexcept {
  double rectangleEast = this->_east;
  double rectangleWest = this->_west;

  double otherRectangleEast = other._east;
  double otherRectangleWest = other._west;

  if (rectangleEast < rectangleWest && otherRectangleEast > 0.0) {
    rectangleEast += CesiumUtility::Math::TwoPi;
  } else if (otherRectangleEast < otherRectangleWest && rectangleEast > 0.0) {
    otherRectangleEast += CesiumUtility::Math::TwoPi;
  }

  if (rectangleEast < rectangleWest && otherRectangleWest < 0.0) {
    otherRectangleWest += CesiumUtility::Math::TwoPi;
  } else if (otherRectangleEast < otherRectangleWest && rectangleWest < 0.0) {
    rectangleWest += CesiumUtility::Math::TwoPi;
  }

  double west = glm::min(rectangleWest, otherRectangleWest);
  double east = glm::max(rectangleEast, otherRectangleEast);

  // convertLongitudeRange will wrap values that are greater *or equal* to PI,
  // which means a rectangle from [-PI, PI] would be wrapped to [-PI, -PI] - a
  // completely different result. This is not what we want.
  if (west != CesiumUtility::Math::OnePi) {
    west = CesiumUtility::Math::convertLongitudeRange(west);
  }

  if (east != CesiumUtility::Math::OnePi) {
    east = CesiumUtility::Math::convertLongitudeRange(east);
  }

  return GlobeRectangle(
      west,
      glm::min(this->_south, other._south),
      east,
      glm::max(this->_north, other._north));
}

glm::dvec2 GlobeRectangle::computeNormalizedCoordinates(
    const Cartographic& cartographic) const noexcept {
  double east = this->_east;
  double cartoLong = cartographic.longitude;
  if (east < this->_west) {
    east += CesiumUtility::Math::TwoPi;
    if (cartoLong < this->_west) {
      cartoLong += CesiumUtility::Math::TwoPi;
    }
  }

  return glm::dvec2(
      (cartoLong - this->_west) / (east - this->_west),
      (cartographic.latitude - this->_south) / (this->_north - this->_south));
}

std::pair<GlobeRectangle, std::optional<GlobeRectangle>>
GlobeRectangle::splitAtAntiMeridian() const noexcept {
  if (this->_west <= this->_east) {
    return {*this, std::nullopt};
  }

  GlobeRectangle a(this->_west, this->_south, Math::OnePi, this->_north);
  GlobeRectangle b(-Math::OnePi, this->_south, this->_east, this->_north);

  if (a.computeWidth() > b.computeWidth()) {
    return {a, b};
  } else {
    return {b, a};
  }
}

bool GlobeRectangle::equals(
    const GlobeRectangle& left,
    const GlobeRectangle& right) noexcept {
  return left._north == right._north && left._west == right._west &&
         left._south == right._south && left._east == right._east;
}

bool GlobeRectangle::equalsEpsilon(
    const GlobeRectangle& left,
    const GlobeRectangle& right,
    double relativeEpsilon) noexcept {
  return Math::equalsEpsilon(left._north, right._north, relativeEpsilon) &&
         Math::equalsEpsilon(left._west, right._west, relativeEpsilon) &&
         Math::equalsEpsilon(left._south, right._south, relativeEpsilon) &&
         Math::equalsEpsilon(left._east, right._east, relativeEpsilon);
}

} // namespace CesiumGeospatial
