#pragma once

// FTL math rendering: Cook-Torrance PBR BRDF, tone mapping, exact piecewise
// sRGB transfer, tangent basis, L2 spherical harmonics and low-discrepancy /
// dither sequences. Column vectors, right-handed cameras, linear RGB.
// FTL math рендер: Cook-Torrance PBR BRDF, tone mapping, точный кусочно-заданный
// sRGB, базис TBN, сферические гармоники L2 и низкодискретные/дизеринг
// последовательности. Векторы-столбцы, правая система, линейный RGB.

#include "../types.hpp"
#include "core.hpp"

namespace ftl::ma::render {

using core::Abs;
using core::Clamp;
using core::IsFinite;
using core::Max;
using core::QuietNaN;
using core::Vec2;
using core::Vec3;

namespace detail {

// Pow with domain base >= 0 or NaN warning; uses core Exp/Log (~1e-5 rel).
inline float PowNonNegative(float base, float exponent) noexcept {
    if (core::IsNan(base) || core::IsNan(exponent)) {
        return QuietNaN();
    }
    if (exponent == 0.0f) {
        return 1.0f;
    }
    if (base == 0.0f) {
        return exponent > 0.0f ? 0.0f : core::PositiveInfinity();
    }
    if (base < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "PowNonNegative received negative base; returning NaN",
                       "PowNonNegative получил отрицательное основание; возвращён NaN");
        return QuietNaN();
    }
    if (base == 1.0f) {
        return 1.0f;
    }
    return core::Exp(core::Log(base) * exponent);
}

inline float Pow5(float value) noexcept {
    const float v2 = value * value;
    return v2 * v2 * value;
}

inline double FloorDouble(double value) noexcept {
    if (value >= 0.0 && value < 4.0e18) {
        const long long truncated = static_cast<long long>(value);
        const double td = static_cast<double>(truncated);
        return td > value ? td - 1.0 : td;
    }
    if (value < 0.0 && value > -4.0e18) {
        const long long truncated = static_cast<long long>(value);
        const double td = static_cast<double>(truncated);
        return td > value ? td - 1.0 : td;
    }
    return value;
}

inline bool FiniteVec(const Vec3& v) noexcept {
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

inline bool FiniteDouble(double value) noexcept {
    return (core::DoubleBits(value) & 0x7ff0000000000000ull) != 0x7ff0000000000000ull;
}

// Saturates to [0, 1]; negative values and NaN map to 0.
inline double SaturateDouble(double value) noexcept {
    if (!(value > 0.0)) {
        return 0.0;
    }
    return value < 1.0 ? value : 1.0;
}

inline double AcesNarkowiczDouble(double value) noexcept {
    const double v = value > 0.0 ? value : 0.0;
    const double numerator = v * (2.51 * v + 0.03);
    const double denominator = v * (2.43 * v + 0.59) + 0.14;
    if (!FiniteDouble(numerator) || !FiniteDouble(denominator) ||
        !(denominator > 0.0)) {
        return 1.0;
    }
    const double mapped = numerator / denominator;
    if (!FiniteDouble(mapped)) {
        return 1.0;
    }
    return SaturateDouble(mapped);
}

inline double RrtOdtFitDouble(double v) noexcept {
    const double numerator = v * (v + 0.0245786) - 0.000090537;
    const double denominator = v * (0.983729 * v + 0.4329510) + 0.238081;
    if (!FiniteDouble(numerator) || !FiniteDouble(denominator)) {
        return v > 0.0 ? (1.0 / 0.983729) : 0.0;
    }
    const double absDen = denominator < 0.0 ? -denominator : denominator;
    if (!(absDen > 1e-300)) {
        return 0.0;
    }
    const double fit = numerator / denominator;
    if (!FiniteDouble(fit)) {
        return v > 0.0 ? (1.0 / 0.983729) : 0.0;
    }
    return fit;
}

} // namespace detail

// ---------------------------------------------------------------------------
// Cook-Torrance PBR BRDF
// ---------------------------------------------------------------------------

// Trowbridge-Reitz GGX NDF with Disney roughness remap alpha = roughness^2:
//   D(h) = alpha^2 / (pi * ((N.H)^2 (alpha^2 - 1) + 1)^2)
// Perfect mirror (roughness == 0) is a Dirac distribution; finite evaluation
// returns 0 to avoid 0/0.
inline float GgxNdf(float ndoth, float roughness) noexcept {
    if (!IsFinite(ndoth) || !IsFinite(roughness)) {
        FTL_MA_WARN_AT("FTL-MA-02", "GgxNdf received non-finite input; returning 0",
                       "GgxNdf получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    const float r = Clamp(roughness, 0.0f, 1.0f);
    const float alpha = r * r;
    const float alpha2 = alpha * alpha;
    if (alpha2 <= 1e-12f) {
        return 0.0f;
    }
    const float nh = Clamp(ndoth, 0.0f, 1.0f);
    // Algebraically equal to nh^2 (alpha^2 - 1) + 1, avoiding cancellation
    // near nh = 1 for small alpha.
    const float nh2 = nh * nh;
    const float denominator = nh2 * alpha2 + (1.0f - nh2);
    if (denominator <= 1e-20f) {
        return 0.0f;
    }
    return alpha2 / (core::kPi * denominator * denominator);
}

// Smith Schlick-GGX geometry term, direct lighting k = (roughness + 1)^2 / 8.
inline float GeometrySchlickGgxDirect(float ndotv, float ndotl, float roughness) noexcept {
    if (!IsFinite(ndotv) || !IsFinite(ndotl) || !IsFinite(roughness)) {
        FTL_MA_WARN_AT("FTL-MA-02", "GeometrySchlickGgxDirect received non-finite input",
                       "GeometrySchlickGgxDirect получил не-конечные данные");
        return 0.0f;
    }
    const float r = Clamp(roughness, 0.0f, 1.0f) + 1.0f;
    const float k = (r * r) * 0.125f;
    const float nv = Clamp(ndotv, 0.0f, 1.0f);
    const float nl = Clamp(ndotl, 0.0f, 1.0f);
    const float denomV = nv * (1.0f - k) + k;
    const float denomL = nl * (1.0f - k) + k;
    if (denomV <= 1e-20f || denomL <= 1e-20f) {
        return 0.0f;
    }
    return (nv / denomV) * (nl / denomL);
}

// Smith Schlick-GGX geometry term, IBL k = roughness^2 / 2.
inline float GeometrySchlickGgxIbl(float ndotv, float ndotl, float roughness) noexcept {
    if (!IsFinite(ndotv) || !IsFinite(ndotl) || !IsFinite(roughness)) {
        FTL_MA_WARN_AT("FTL-MA-02", "GeometrySchlickGgxIbl received non-finite input",
                       "GeometrySchlickGgxIbl получил не-конечные данные");
        return 0.0f;
    }
    const float r = Clamp(roughness, 0.0f, 1.0f);
    const float k = r * r * 0.5f;
    const float nv = Clamp(ndotv, 0.0f, 1.0f);
    const float nl = Clamp(ndotl, 0.0f, 1.0f);
    const float denomV = nv * (1.0f - k) + k;
    const float denomL = nl * (1.0f - k) + k;
    if (denomV <= 1e-20f || denomL <= 1e-20f) {
        return 0.0f;
    }
    return (nv / denomV) * (nl / denomL);
}

inline float GeometrySmith(float ndotv, float ndotl, float roughness, bool direct) noexcept {
    return direct ? GeometrySchlickGgxDirect(ndotv, ndotl, roughness)
                  : GeometrySchlickGgxIbl(ndotv, ndotl, roughness);
}

// Fresnel-Schlick: F = f0 + (1 - f0) (1 - cosTheta)^5.
inline float FresnelSchlick(float cosTheta, float f0) noexcept {
    if (!IsFinite(cosTheta) || !IsFinite(f0)) {
        FTL_MA_WARN_AT("FTL-MA-02", "FresnelSchlick received non-finite input; returning 0",
                       "FresnelSchlick получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    const float c = 1.0f - Clamp(cosTheta, 0.0f, 1.0f);
    const float f = Clamp(f0, 0.0f, 1.0f);
    return f + (1.0f - f) * detail::Pow5(c);
}

// Roughness-aware Fresnel for IBL (max(1 - roughness, f0) replaces 1).
inline float FresnelSchlickRoughness(float cosTheta, float f0, float roughness) noexcept {
    if (!IsFinite(cosTheta) || !IsFinite(f0) || !IsFinite(roughness)) {
        FTL_MA_WARN_AT("FTL-MA-02", "FresnelSchlickRoughness received non-finite input; returning 0",
                       "FresnelSchlickRoughness получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    const float c = 1.0f - Clamp(cosTheta, 0.0f, 1.0f);
    const float f = Clamp(f0, 0.0f, 1.0f);
    const float maxF = Max(1.0f - Clamp(roughness, 0.0f, 1.0f), f);
    return f + (maxF - f) * detail::Pow5(c);
}

inline Vec3 FresnelSchlick(float cosTheta, const Vec3& f0) noexcept {
    if (!IsFinite(cosTheta) || !detail::FiniteVec(f0)) {
        FTL_MA_WARN_AT("FTL-MA-02", "FresnelSchlick(Vec3) received non-finite input; returning zero",
                       "FresnelSchlick(Vec3) получил не-конечные данные; возвращён ноль");
        return Vec3{};
    }
    const float c = 1.0f - Clamp(cosTheta, 0.0f, 1.0f);
    const float p = detail::Pow5(c);
    return Vec3{Clamp(f0.x, 0.0f, 1.0f) + (1.0f - Clamp(f0.x, 0.0f, 1.0f)) * p,
                Clamp(f0.y, 0.0f, 1.0f) + (1.0f - Clamp(f0.y, 0.0f, 1.0f)) * p,
                Clamp(f0.z, 0.0f, 1.0f) + (1.0f - Clamp(f0.z, 0.0f, 1.0f)) * p};
}

struct BrdfTerms {
    float Ndf = 0.0f;
    float Geometry = 0.0f;
    Vec3 Fresnel{};
    Vec3 Specular{};
    Vec3 Diffuse{};
    Vec3 Total{};
};

// Full Cook-Torrance microfacet terms:
//   F0 = lerp(0.04, baseColor, metallic)
//   spec = D * G * F / (4 (N.V) (N.L))
//   kd = (1 - F) (1 - metallic), diffuse = kd * baseColor / pi
// Both N, V, L are expected roughly unit (normalized internally).
inline BrdfTerms CookTorranceTerms(const Vec3& normalIn, const Vec3& viewIn, const Vec3& lightIn,
                                   const Vec3& baseColor, float metallic, float roughness) noexcept {
    BrdfTerms terms;
    if (!detail::FiniteVec(normalIn) || !detail::FiniteVec(viewIn) || !detail::FiniteVec(lightIn) ||
        !detail::FiniteVec(baseColor) || !IsFinite(metallic) || !IsFinite(roughness)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "CookTorranceTerms received non-finite input; returning zero",
                       "CookTorranceTerms получил не-конечные данные; возвращён ноль");
        return terms;
    }
    Vec3 normal = normalIn;
    Vec3 view = viewIn;
    Vec3 light = lightIn;
    if (!core::NormalizeSafe(normal) || !core::NormalizeSafe(view) ||
        !core::NormalizeSafe(light)) {
        return terms;
    }
    const float ndotlRaw = core::Dot(normal, light);
    const float ndotvRaw = core::Dot(normal, view);
    if (!(ndotlRaw > 0.0f) || !(ndotvRaw > 0.0f)) {
        return terms;
    }
    Vec3 halfVector = view + light;
    if (!core::NormalizeSafe(halfVector)) {
        return terms;
    }
    const float ndotl = Max(ndotlRaw, 1e-6f);
    const float ndotv = Max(ndotvRaw, 1e-6f);
    const float ndoth = Clamp(core::Dot(normal, halfVector), 0.0f, 1.0f);
    const float vdoth = Clamp(core::Dot(view, halfVector), 0.0f, 1.0f);
    const float metal = Clamp(metallic, 0.0f, 1.0f);
    const float rough = Clamp(roughness, 0.0f, 1.0f);
    const float d = GgxNdf(ndoth, rough);
    const float g = GeometrySchlickGgxDirect(ndotv, ndotl, rough);
    const Vec3 f0{core::Lerp(0.04f, baseColor.x, metal),
                  core::Lerp(0.04f, baseColor.y, metal),
                  core::Lerp(0.04f, baseColor.z, metal)};
    const Vec3 fresnel = FresnelSchlick(vdoth, f0);
    const float specScale = d * g / (4.0f * ndotv * ndotl);
    terms.Ndf = d;
    terms.Geometry = g;
    terms.Fresnel = fresnel;
    terms.Specular = fresnel * specScale;
    const float oneMinusMetal = 1.0f - metal;
    const Vec3 kd{(1.0f - fresnel.x) * oneMinusMetal, (1.0f - fresnel.y) * oneMinusMetal,
                  (1.0f - fresnel.z) * oneMinusMetal};
    const Vec3 diffuseAlbedo = core::Mul(kd, baseColor) / core::kPi;
    terms.Diffuse = diffuseAlbedo;
    terms.Total = terms.Diffuse + terms.Specular;
    if (!detail::FiniteVec(terms.Total) || !IsFinite(terms.Ndf) || !IsFinite(terms.Geometry)) {
        FTL_MA_WARN_AT("FTL-MA-02", "CookTorranceTerms produced non-finite output; returning zero",
                       "CookTorranceTerms получил не-конечный результат; возвращён ноль");
        terms = BrdfTerms{};
    }
    return terms;
}

inline Vec3 CookTorranceBrdf(const Vec3& normal, const Vec3& view, const Vec3& light,
                             const Vec3& baseColor, float metallic, float roughness) noexcept {
    return CookTorranceTerms(normal, view, light, baseColor, metallic, roughness).Total;
}

// ---------------------------------------------------------------------------
// Tone mapping and exposure
// ---------------------------------------------------------------------------

// Narkowicz 2015 ACES filmic fit:
//   f(x) = x (2.51 x + 0.03) / (x (2.43 x + 0.59) + 0.14)
// Evaluated in double and saturated to [0, 1] to avoid inf/inf on HDR input.
inline float AcesFilmicNarkowicz(float x) noexcept {
    if (!IsFinite(x)) {
        FTL_MA_WARN_AT("FTL-MA-02", "AcesFilmicNarkowicz received non-finite input; returning 0",
                       "AcesFilmicNarkowicz получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    return static_cast<float>(detail::AcesNarkowiczDouble(static_cast<double>(x)));
}

inline Vec3 AcesFilmicNarkowicz(const Vec3& color, float exposure = 1.0f) noexcept {
    if (!detail::FiniteVec(color) || !IsFinite(exposure)) {
        FTL_MA_WARN_AT("FTL-MA-02", "AcesFilmicNarkowicz(Vec3) received non-finite input",
                       "AcesFilmicNarkowicz(Vec3) получил не-конечные данные");
        return Vec3{};
    }
    const double scale = exposure > 0.0f ? static_cast<double>(exposure) : 0.0;
    return Vec3{
        static_cast<float>(detail::AcesNarkowiczDouble(static_cast<double>(color.x) * scale)),
        static_cast<float>(detail::AcesNarkowiczDouble(static_cast<double>(color.y) * scale)),
        static_cast<float>(detail::AcesNarkowiczDouble(static_cast<double>(color.z) * scale))};
}

// Stephen Hill RRT+ODT rational fit used by the ACES Filmic fit.
inline float AcesRrtOdtFit(float v) noexcept {
    if (!IsFinite(v)) {
        FTL_MA_WARN_AT("FTL-MA-02", "AcesRrtOdtFit received non-finite input; returning 0",
                       "AcesRrtOdtFit получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    const float result =
        static_cast<float>(detail::RrtOdtFitDouble(static_cast<double>(v)));
    return IsFinite(result) ? result : 0.0f;
}

// Hill ACES fit (2016): input matrix (ACEScg-like to RRT working space),
// RRT+ODT fit, output matrix. Coefficients are from the published fit:
//   Input:  [0.59719 0.35458 0.04823; 0.07600 0.90834 0.01566;
//            0.02840 0.13383 0.83777]
//   Output: [1.60475 -0.53108 -0.07367; -0.10208 1.10813 -0.00605;
//            -0.00327 -0.07276 1.07602]
// Input is pre-scaled by exposure / 0.6 as in the reference implementation.
inline Vec3 AcesFilmicHill(const Vec3& color, float exposure = 1.0f) noexcept {
    if (!detail::FiniteVec(color) || !IsFinite(exposure)) {
        FTL_MA_WARN_AT("FTL-MA-02", "AcesFilmicHill received non-finite input; returning zero",
                       "AcesFilmicHill получил не-конечные данные; возвращён ноль");
        return Vec3{};
    }
    // Double evaluation keeps HDR values up to FLT_MAX * exposure finite.
    const double scale = (exposure > 0.0f ? static_cast<double>(exposure) : 0.0) / 0.6;
    const double r = (color.x > 0.0f ? static_cast<double>(color.x) : 0.0) * scale;
    const double g = (color.y > 0.0f ? static_cast<double>(color.y) : 0.0) * scale;
    const double b = (color.z > 0.0f ? static_cast<double>(color.z) : 0.0) * scale;
    const double ir = 0.59719 * r + 0.35458 * g + 0.04823 * b;
    const double ig = 0.07600 * r + 0.90834 * g + 0.01566 * b;
    const double ib = 0.02840 * r + 0.13383 * g + 0.83777 * b;
    const double fr = detail::RrtOdtFitDouble(ir);
    const double fg = detail::RrtOdtFitDouble(ig);
    const double fb = detail::RrtOdtFitDouble(ib);
    const double orr = 1.60475 * fr - 0.53108 * fg - 0.07367 * fb;
    const double org = -0.10208 * fr + 1.10813 * fg - 0.00605 * fb;
    const double orb = -0.00327 * fr - 0.07276 * fg + 1.07602 * fb;
    return Vec3{static_cast<float>(detail::SaturateDouble(orr)),
                static_cast<float>(detail::SaturateDouble(org)),
                static_cast<float>(detail::SaturateDouble(orb))};
}

// Reinhard x / (1 + x), non-negative domain.
inline float Reinhard(float x) noexcept {
    if (!IsFinite(x)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Reinhard received non-finite input; returning 0",
                       "Reinhard получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    const float v = Max(x, 0.0f);
    return v / (1.0f + v);
}

inline Vec3 Reinhard(const Vec3& color) noexcept {
    if (!detail::FiniteVec(color)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Reinhard(Vec3) received non-finite input; returning zero",
                       "Reinhard(Vec3) получил не-конечные данные; возвращён ноль");
        return Vec3{};
    }
    return Vec3{Reinhard(color.x), Reinhard(color.y), Reinhard(color.z)};
}

// Extended Reinhard with white point: x (1 + x / w^2) / (1 + x).
inline Vec3 ReinhardExtended(const Vec3& color, float whitePoint) noexcept {
    if (!detail::FiniteVec(color) || !IsFinite(whitePoint) || !(whitePoint > 0.0f)) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "ReinhardExtended received invalid input or non-positive white point",
                       "ReinhardExtended получил некорректные данные или whitePoint <= 0");
        return Vec3{};
    }
    const double w = static_cast<double>(whitePoint);
    const double invWhiteSq = 1.0 / (w * w);
    auto map = [invWhiteSq](float x) noexcept {
        const double v = x > 0.0f ? static_cast<double>(x) : 0.0;
        const double mapped = v * (1.0 + v * invWhiteSq) / (1.0 + v);
        return static_cast<float>(detail::SaturateDouble(mapped));
    };
    return Vec3{map(color.x), map(color.y), map(color.z)};
}

// Linear exposure multiplier: color * exposure.
inline Vec3 ApplyExposure(const Vec3& color, float exposure) noexcept {
    if (!detail::FiniteVec(color) || !IsFinite(exposure) || exposure < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07", "ApplyExposure received invalid input or negative exposure",
                       "ApplyExposure получил некорректные данные или отрицательную экспозицию");
        return Vec3{};
    }
    return color * exposure;
}

// Converts exposure value (stops) to linear multiplier 2^ev.
inline float ExposureFromEv(float ev) noexcept {
    if (!IsFinite(ev)) {
        FTL_MA_WARN_AT("FTL-MA-02", "ExposureFromEv received non-finite EV; returning 1",
                       "ExposureFromEv получил не-конечное EV; возвращена 1");
        return 1.0f;
    }
    return core::Exp(ev * core::kLn2);
}

// ---------------------------------------------------------------------------
// Exact piecewise sRGB transfer (IEC 61966-2-1)
// ---------------------------------------------------------------------------

// Linear -> sRGB: c <= 0.0031308 ? 12.92 c : 1.055 c^(1/2.4) - 0.055.
inline float LinearToSrgb(float linear) noexcept {
    if (core::IsNan(linear)) {
        return linear;
    }
    if (linear <= 0.0031308f) {
        return linear * 12.92f;
    }
    return 1.055f * detail::PowNonNegative(linear, 1.0f / 2.4f) - 0.055f;
}

// sRGB -> Linear: c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055)^2.4.
inline float SrgbToLinear(float srgb) noexcept {
    if (core::IsNan(srgb)) {
        return srgb;
    }
    if (srgb <= 0.04045f) {
        return srgb / 12.92f;
    }
    return detail::PowNonNegative((srgb + 0.055f) / 1.055f, 2.4f);
}

inline Vec3 LinearToSrgb(const Vec3& linear) noexcept {
    if (!detail::FiniteVec(linear)) {
        FTL_MA_WARN_AT("FTL-MA-02", "LinearToSrgb received non-finite color; returning zero",
                       "LinearToSrgb получил не-конечный цвет; возвращён ноль");
        return Vec3{};
    }
    return Vec3{LinearToSrgb(linear.x), LinearToSrgb(linear.y), LinearToSrgb(linear.z)};
}

inline Vec3 SrgbToLinear(const Vec3& srgb) noexcept {
    if (!detail::FiniteVec(srgb)) {
        FTL_MA_WARN_AT("FTL-MA-02", "SrgbToLinear received non-finite color; returning zero",
                       "SrgbToLinear получил не-конечный цвет; возвращён ноль");
        return Vec3{};
    }
    return Vec3{SrgbToLinear(srgb.x), SrgbToLinear(srgb.y), SrgbToLinear(srgb.z)};
}

// ---------------------------------------------------------------------------
// Tangent basis TBN
// ---------------------------------------------------------------------------

struct Tbn {
    Vec3 Tangent{};
    Vec3 Bitangent{};
    Vec3 Normal{};
    bool Valid = false;
};

// Gram-Schmidt orthonormalization: T' = normalize(T - N (N.T)),
// B = handedness * (N x T'). Handedness +1 gives T x B = N (right-handed);
// -1 gives T x B = -N (left-handed, e.g. DirectX-style bitangent sign).
inline Tbn BuildTbn(const Vec3& normalIn, const Vec3& tangentIn,
                    float handednessSign = 1.0f) noexcept {
    Tbn result;
    if (!detail::FiniteVec(normalIn) || !detail::FiniteVec(tangentIn) ||
        !IsFinite(handednessSign)) {
        FTL_MA_WARN_AT("FTL-MA-02", "BuildTbn received non-finite input",
                       "BuildTbn получил не-конечные данные");
        return result;
    }
    Vec3 normal = normalIn;
    if (!core::NormalizeSafe(normal)) {
        FTL_MA_WARN_AT("FTL-MA-01", "BuildTbn received zero normal",
                       "BuildTbn получил нулевую нормаль");
        return result;
    }
    Vec3 tangent = tangentIn;
    const float tangentLenSq = core::LengthSq(tangent);
    bool usableTangent = tangentLenSq > core::kNormalizeEpsilon;
    if (usableTangent) {
        tangent = tangent * (1.0f / core::Sqrt(tangentLenSq));
        tangent = tangent - normal * core::Dot(normal, tangent);
        usableTangent = core::LengthSq(tangent) > 1e-10f;
    }
    if (!usableTangent) {
        const Vec3 axis = Abs(normal.x) < 0.9f ? Vec3{1.0f, 0.0f, 0.0f}
                                               : Vec3{0.0f, 1.0f, 0.0f};
        tangent = core::Cross(normal, axis);
        if (!core::NormalizeSafe(tangent)) {
            FTL_MA_WARN_AT("FTL-MA-04", "BuildTbn degenerated tangent fallback",
                           "BuildTbn не смог построить резервную касательную");
            return result;
        }
    } else if (!core::NormalizeSafe(tangent)) {
        return result;
    }
    const float sign = handednessSign < 0.0f ? -1.0f : 1.0f;
    if (handednessSign == 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07", "BuildTbn received zero handedness; using +1",
                       "BuildTbn получил нулевую ориентацию; используется +1");
    }
    result.Normal = normal;
    result.Tangent = tangent;
    result.Bitangent = core::Cross(normal, tangent) * sign;
    result.Valid = true;
    return result;
}

// ---------------------------------------------------------------------------
// Real Spherical Harmonics L2
// ---------------------------------------------------------------------------

// Real SH basis for unit direction (x, y, z) with the standard ordering:
//   Y00  = 0.28209479177387814
//   Y1-1 = 0.4886025119029199 y        Y10 = 0.4886025119029199 z
//   Y11  = 0.4886025119029199 x
//   Y2-2 = 1.0925484305920792 x y      Y2-1 = 1.0925484305920792 y z
//   Y20  = 0.31539156525252005 (3 z^2 - 1)
//   Y21  = 1.0925484305920792 x z      Y22 = 0.5462742152960396 (x^2 - y^2)
inline bool ShBasisL2(const Vec3& directionIn, float out[9]) noexcept {
    if (out == nullptr) {
        return false;
    }
    if (!detail::FiniteVec(directionIn)) {
        FTL_MA_WARN_AT("FTL-MA-02", "ShBasisL2 received non-finite direction",
                       "ShBasisL2 получил не-конечное направление");
        for (int i = 0; i < 9; ++i) {
            out[i] = 0.0f;
        }
        return false;
    }
    Vec3 d = directionIn;
    if (!core::NormalizeSafe(d)) {
        FTL_MA_WARN_AT("FTL-MA-01", "ShBasisL2 received zero direction",
                       "ShBasisL2 получил нулевое направление");
        for (int i = 0; i < 9; ++i) {
            out[i] = 0.0f;
        }
        return false;
    }
    out[0] = 0.28209479177387814f;
    out[1] = 0.4886025119029199f * d.y;
    out[2] = 0.4886025119029199f * d.z;
    out[3] = 0.4886025119029199f * d.x;
    out[4] = 1.0925484305920792f * d.x * d.y;
    out[5] = 1.0925484305920792f * d.y * d.z;
    out[6] = 0.31539156525252005f * (3.0f * d.z * d.z - 1.0f);
    out[7] = 1.0925484305920792f * d.x * d.z;
    out[8] = 0.5462742152960396f * (d.x * d.x - d.y * d.y);
    return true;
}

// Diffuse irradiance convolution constants for the L2 real SH basis:
//   E(n) = A0 c00 Y00 + A1 sum_{1m} c1m Y1m + A2 sum_{2m} c2m Y2m
// with A0 = pi, A1 = 2 pi / 3, A2 = pi / 4 (Ramamoorthi & Hanrahan).
// Lambertian reflected radiance is albedo * E(n) / pi.
inline constexpr float kShIrradianceA0 = core::kPi;
inline constexpr float kShIrradianceA1 = 2.0f * core::kPi / 3.0f;
inline constexpr float kShIrradianceA2 = core::kPi * 0.25f;

struct ShL2 {
    float c[9] = {};

    constexpr void Clear() noexcept {
        for (int i = 0; i < 9; ++i) {
            c[i] = 0.0f;
        }
    }

    // Accumulates c += radiance * Y(dir) * weight; weight usually includes
    // solid angle (e.g. 4 pi / sampleCount for uniform sphere samples).
    bool Accumulate(const Vec3& direction, float radiance, float weight = 1.0f) noexcept {
        if (!IsFinite(radiance) || !IsFinite(weight)) {
            FTL_MA_WARN_AT("FTL-MA-02", "ShL2::Accumulate received non-finite value",
                           "ShL2::Accumulate получил не-конечное значение");
            return false;
        }
        float basis[9];
        if (!ShBasisL2(direction, basis)) {
            return false;
        }
        const float scale = radiance * weight;
        for (int i = 0; i < 9; ++i) {
            c[i] += basis[i] * scale;
        }
        return true;
    }

    // Reconstructs radiance L(dir) = sum c_i Y_i(dir).
    float Radiance(const Vec3& direction) const noexcept {
        float basis[9];
        if (!ShBasisL2(direction, basis)) {
            return 0.0f;
        }
        float sum = 0.0f;
        for (int i = 0; i < 9; ++i) {
            sum += c[i] * basis[i];
        }
        return sum;
    }

    // Reconstructs diffuse irradiance E(n) for normal n.
    float Irradiance(const Vec3& normal) const noexcept {
        float basis[9];
        if (!ShBasisL2(normal, basis)) {
            return 0.0f;
        }
        const float a[9] = {kShIrradianceA0, kShIrradianceA1, kShIrradianceA1,
                            kShIrradianceA1, kShIrradianceA2, kShIrradianceA2,
                            kShIrradianceA2, kShIrradianceA2, kShIrradianceA2};
        float sum = 0.0f;
        for (int i = 0; i < 9; ++i) {
            sum += a[i] * c[i] * basis[i];
        }
        return sum;
    }
};

struct ShL2Color {
    Vec3 c[9] = {};

    constexpr void Clear() noexcept {
        for (int i = 0; i < 9; ++i) {
            c[i] = Vec3{};
        }
    }

    bool Accumulate(const Vec3& direction, const Vec3& radiance, float weight = 1.0f) noexcept {
        if (!detail::FiniteVec(radiance) || !IsFinite(weight)) {
            FTL_MA_WARN_AT("FTL-MA-02", "ShL2Color::Accumulate received non-finite value",
                           "ShL2Color::Accumulate получил не-конечное значение");
            return false;
        }
        float basis[9];
        if (!ShBasisL2(direction, basis)) {
            return false;
        }
        const Vec3 scale = radiance * weight;
        for (int i = 0; i < 9; ++i) {
            c[i] += scale * basis[i];
        }
        return true;
    }

    Vec3 Irradiance(const Vec3& normal) const noexcept {
        float basis[9];
        if (!ShBasisL2(normal, basis)) {
            return Vec3{};
        }
        float a0 = kShIrradianceA0;
        float a1 = kShIrradianceA1;
        float a2 = kShIrradianceA2;
        Vec3 sum{};
        for (int i = 0; i < 9; ++i) {
            const float band = i == 0 ? a0 : (i < 4 ? a1 : a2);
            sum += c[i] * (band * basis[i]);
        }
        return sum;
    }
};

// ---------------------------------------------------------------------------
// Low-discrepancy sequences and Bayer dithering
// ---------------------------------------------------------------------------

// Radical inverse in the given base for zero-based index.
inline float Halton(Size index, Uint32 base) noexcept {
    if (base < 2u) {
        FTL_MA_WARN_AT("FTL-MA-07", "Halton received base < 2; returning 0",
                       "Halton получил основание < 2; возвращён 0");
        return 0.0f;
    }
    const float baseF = static_cast<float>(base);
    const Size baseSize = static_cast<Size>(base);
    float factor = 1.0f;
    float result = 0.0f;
    Size i = index;
    while (i > 0u) {
        factor /= baseF;
        result += factor * static_cast<float>(i % baseSize);
        i /= baseSize;
    }
    return result;
}

// Halton point (base 2, base 3) for zero-based index.
inline Vec2 Halton2D(Size index) noexcept {
    return Vec2{Halton(index, 2u), Halton(index, 3u)};
}

// R2 sequence with plastic constant alpha = root(x^3 = x + 1) =
// 1.324717957244746026; g = (1/alpha, 1/alpha^2), point_i = frac(0.5 + i g).
inline Vec2 R2(Size index) noexcept {
    const double plastic = 1.32471795724474602596;
    const double g1 = 1.0 / plastic;
    const double g2 = 1.0 / (plastic * plastic);
    const double i = static_cast<double>(index);
    double x = 0.5 + g1 * i;
    double y = 0.5 + g2 * i;
    x -= detail::FloorDouble(x);
    y -= detail::FloorDouble(y);
    return Vec2{static_cast<float>(x), static_cast<float>(y)};
}

// Recursive Bayer matrix index (order 4 for 4x4, order 8 for 8x8):
// M_2 = [[0,2],[3,1]], M_2n = [[4 M_n, 4 M_n + 2],[4 M_n + 3, 4 M_n + 1]].
inline constexpr Uint32 BayerIndex(int x, int y, int size) noexcept {
    int levels = 0;
    int n = size;
    while (n > 1) {
        n >>= 1;
        ++levels;
    }
    const Uint32 mask = size > 1 ? static_cast<Uint32>((size - 1) & 0x7fffffff) : 0u;
    const Uint32 ux = static_cast<Uint32>(x) & mask;
    const Uint32 uy = static_cast<Uint32>(y) & mask;
    Uint32 value = 0u;
    for (int bit = 0; bit < levels; ++bit) {
        const Uint32 xb = (ux >> bit) & 1u;
        const Uint32 yb = (uy >> bit) & 1u;
        Uint32 digit = 0u;
        if (yb == 0u) {
            digit = xb != 0u ? 2u : 0u;
        } else {
            digit = xb != 0u ? 1u : 3u;
        }
        value = value * 4u + digit;
    }
    return value;
}

// Bayer threshold in [0, 1): index / (size * size).
inline constexpr float Bayer4x4(int x, int y) noexcept {
    return static_cast<float>(BayerIndex(x, y, 4)) * (1.0f / 16.0f);
}

inline constexpr float Bayer8x8(int x, int y) noexcept {
    return static_cast<float>(BayerIndex(x, y, 8)) * (1.0f / 64.0f);
}

} // namespace ftl::ma::render
