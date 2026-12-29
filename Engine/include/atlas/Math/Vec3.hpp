#pragma once
#include <cmath>
#include <stdexcept>

namespace atlas {
struct Vec3 {
    float x{}, y{}, z{};
    Vec3 operator+(Vec3 b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vec3 operator-(Vec3 b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vec3 operator*(float s) const { return {x*s, y*s, z*s}; }
    float dot(Vec3 b) const { return x*b.x + y*b.y + z*b.z; }
    Vec3 cross(Vec3 b) const { return {y*b.z-z*b.y, z*b.x-x*b.z, x*b.y-y*b.x}; }
    Vec3 unit() const {
        float length = std::sqrt(dot(*this));
        if (length < 1e-7f) throw std::invalid_argument("Zero direction");
        return *this * (1.f/length);
    }
};
}
