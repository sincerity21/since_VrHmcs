#pragma once

// VrHmcs — Minimal UE4-compatible vector/rotator/quaternion helpers.
// Matches UE4 left-handed Z-up conventions (X=Forward, Y=Right, Z=Up; +Yaw=Right, +Pitch=Up).
// Written for MSVC 14.0 (VS 2015) /std:c++14.

#include <cmath>

namespace pose {

struct Vec3 {
    float x;
    float y;
    float z;
};

// UE FRotator: { Pitch (Y), Yaw (Z), Roll (X) } in degrees.
struct Rotator {
    float pitch;
    float yaw;
    float roll;
};

struct Quat {
    float x;
    float y;
    float z;
    float w;
};

static const float kPi       = 3.14159265358979323846f;
static const float kDegToRad = kPi / 180.0f;
static const float kRadToDeg = 180.0f / kPi;

inline float Clamp(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline Vec3 MakeVec3(float x, float y, float z) {
    Vec3 v;
    v.x = x;
    v.y = y;
    v.z = z;
    return v;
}

inline Rotator MakeRotator(float pitch, float yaw, float roll) {
    Rotator r;
    r.pitch = pitch;
    r.yaw   = yaw;
    r.roll  = roll;
    return r;
}

inline Quat MakeQuat(float x, float y, float z, float w) {
    Quat q;
    q.x = x;
    q.y = y;
    q.z = z;
    q.w = w;
    return q;
}

inline float Dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 Sub(Vec3 a, Vec3 b) {
    return MakeVec3(a.x - b.x, a.y - b.y, a.z - b.z);
}

inline float Length(Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

inline Vec3 NormalizeVec(Vec3 v) {
    const float len = Length(v);
    if (!(len > 1.0e-6f)) {
        return MakeVec3(1.0f, 0.0f, 0.0f);
    }
    const float inv = 1.0f / len;
    return MakeVec3(v.x * inv, v.y * inv, v.z * inv);
}

inline Quat NormalizeQuat(Quat q) {
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(len > 1.0e-8f)) {
        return MakeQuat(0.0f, 0.0f, 0.0f, 1.0f);
    }
    const float inv = 1.0f / len;
    return MakeQuat(q.x * inv, q.y * inv, q.z * inv, q.w * inv);
}

// UE FRotator::Vector() exact formula.
inline Vec3 ForwardFromRotator(Rotator r) {
    const float sp = std::sin(r.pitch * kDegToRad);
    const float cp = std::cos(r.pitch * kDegToRad);
    const float sy = std::sin(r.yaw * kDegToRad);
    const float cy = std::cos(r.yaw * kDegToRad);
    return MakeVec3(cp * cy, cp * sy, sp);
}

// UE FRotator::Quaternion() exact conversion order.
inline Quat QuatFromRotator(Rotator r) {
    const float hp = r.pitch * kDegToRad * 0.5f;
    const float hy = r.yaw   * kDegToRad * 0.5f;
    const float hr = r.roll  * kDegToRad * 0.5f;
    const float sp = std::sin(hp), cp = std::cos(hp);
    const float sy = std::sin(hy), cy = std::cos(hy);
    const float sr = std::sin(hr), cr = std::cos(hr);
    return NormalizeQuat(MakeQuat(
         cr * sp * sy - sr * cp * cy,
        -cr * sp * cy - sr * cp * sy,
         cr * cp * sy - sr * sp * cy,
         cr * cp * cy + sr * sp * sy));
}

inline Vec3 RotateVector(Quat q, Vec3 v) {
    const float qx = q.x, qy = q.y, qz = q.z, qw = q.w;
    const float cx = qy * v.z - qz * v.y;
    const float cy = qz * v.x - qx * v.z;
    const float cz = qx * v.y - qy * v.x;
    return MakeVec3(
        v.x + 2.0f * qw * cx + 2.0f * (qy * cz - qz * cy),
        v.y + 2.0f * qw * cy + 2.0f * (qz * cx - qx * cz),
        v.z + 2.0f * qw * cz + 2.0f * (qx * cy - qy * cx));
}

// Computes exact UE FRotationMatrix unit axes (X=Forward, Y=Right, Z=Up) from a rotator.
inline void BasisFromRotator(Rotator r, Vec3& outFwd, Vec3& outRight, Vec3& outUp) {
    const Quat q = QuatFromRotator(r);
    outFwd   = RotateVector(q, MakeVec3(1.0f, 0.0f, 0.0f));
    outRight = RotateVector(q, MakeVec3(0.0f, 1.0f, 0.0f));
    outUp    = RotateVector(q, MakeVec3(0.0f, 0.0f, 1.0f));
}

inline Vec3 ForwardFromQuat(Quat q) {
    return RotateVector(NormalizeQuat(q), MakeVec3(1.0f, 0.0f, 0.0f));
}

inline float AngleDegBetween(Vec3 a, Vec3 b) {
    const Vec3 na = NormalizeVec(a);
    const Vec3 nb = NormalizeVec(b);
    const float d = Clamp(Dot(na, nb), -1.0f, 1.0f);
    return std::acos(d) * kRadToDeg;
}

inline bool NearlyEqual(float a, float b, float eps = 1.0e-3f) {
    return std::fabs(a - b) <= eps;
}

} // namespace pose
