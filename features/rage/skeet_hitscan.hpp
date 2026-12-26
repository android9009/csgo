#pragma once

#include <array>
#include <climits>
#include <cmath>
#include <vector>

// Adapted from the skeet reconstruction on branch arena/cb7ae079-csgo:
//   skeet/src/rage_points.cpp        (regular capsule multipoints, primaries)
//   skeet/src/rage_safe_points.cpp   (safe-point bounds over hypotheses)
//   skeet/src/rage_head_points.cpp   (head bound search, simplified caller)
//   skeet/src/rage_point_scaling.cpp (dynamic multipoint scaling)
//   skeet/src/rage_hitchance.cpp     (nearest-hitbox seed classification)
//   skeet/src/rage_math.hpp          (hitgroup multipliers, shots to kill)
//   skeet/src/rage/scanning_refinement.cpp (caller-side bisection, ragebot.cpp)
//
// The skeet originals operate on its own RageVector/RageCapsule types and
// engine bindings; this is the same math expressed on airflow vec3_t and
// studio hitboxes. See PORTING-SKEET.md for what was and was not ported.

namespace skeet_port
{
	struct capsule_t
	{
		vec3_t first{};
		vec3_t second{};
		float radius{};
	};

	inline vec3_t interpolate(const vec3_t& from, const vec3_t& to, float fraction)
	{
		return from + (to - from) * fraction;
	}

	inline vec3_t normalize_skeet(const vec3_t& value, float magnitude)
	{
		// skeet adds 2^-23 instead of dividing by zero.
		const auto inverse = 1.0f / (magnitude + 0x1p-23f);
		return value * inverse;
	}

	inline vec3_t capsule_midpoint(const capsule_t& capsule)
	{
		return (capsule.first + capsule.second) * 0.5f;
	}

	struct point_basis_t
	{
		vec3_t upper{};
		vec3_t side{};
	};

	// skeet rage_point_math.hpp basis_from_axis: side is the axis crossed
	// with world Z (degenerate when the axis is vertical), upper = side x axis.
	inline point_basis_t basis_from_axis(const vec3_t& axis)
	{
		if (axis[0] == 0.0f && axis[1] == 0.0f)
			return { vec3_t{ -axis[2], 0.0f, 0.0f }, vec3_t{ 0.0f, -1.0f, 0.0f } };

		const vec3_t side_delta{ axis[1], -axis[0], 0.0f };
		const auto side = normalize_skeet(side_delta, side_delta.length());

		const vec3_t upper_delta{
			side[1] * axis[2] - side[2] * axis[1],
			side[2] * axis[0] - side[0] * axis[2],
			side[0] * axis[1] - side[1] * axis[0]
		};

		return { normalize_skeet(upper_delta, upper_delta.length()), side };
	}

	// Farthest point of the capsule along a direction.
	inline vec3_t support_point(const capsule_t& capsule, const vec3_t& direction, bool xyz_length = false)
	{
		const auto delta = capsule.second - capsule.first;
		const auto& endpoint = delta.dot(direction) >= 0.0f ? capsule.second : capsule.first;

		const auto magnitude = xyz_length
			? direction.length()
			: std::sqrt((direction[1] * direction[1] + direction[2] * direction[2]) + direction[0] * direction[0]);
		if (!(magnitude > 0.0f))
			return endpoint;

		return endpoint + direction * (capsule.radius / magnitude);
	}

	struct segment_distance_t
	{
		float distance{};
		float projection{};
	};

	// skeet rage_point_scaling.cpp point_segment_distance: distances beyond
	// either endpoint are negative; projection stays signed along the axis.
	inline segment_distance_t point_segment_distance(const vec3_t& point, const vec3_t& from, const vec3_t& to)
	{
		const auto delta = to - from;
		const auto magnitude = delta.length();
		const auto axis = normalize_skeet(delta, magnitude);
		const auto relative = point - from;
		const auto projection = relative.dot(axis);

		if (projection < 0.0f)
			return { -relative.length(), projection };
		if (projection > magnitude)
			return { -(point - to).length(), projection };

		return { (point - (from + axis * projection)).length(), projection };
	}

	// skeet rage_point_scaling.cpp scale_points (dynamic branch): shrink
	// surface points toward the hitbox center so the spread cone at this
	// distance still fits inside the capsule. Points swallowed by the
	// margin are dropped.
	inline void scale_points_dynamic(std::vector<vec3_t>& points, const vec3_t& center,
		const vec3_t& eye, float spread_total, float accuracy01, float max_scale)
	{
		const auto delta = center - eye;
		const auto distance = delta.length();
		if (!(distance > 0.0f))
			return;

		const auto axis = normalize_skeet(delta, distance);
		const auto accuracy = std::clamp(accuracy01, 0.0f, 1.0f);
		const auto margin = (distance * spread_total * accuracy) * accuracy;
		const auto extended = center + axis * 60.0f;

		for (auto it = points.begin(); it != points.end();)
		{
			const auto projected = point_segment_distance(*it, eye, extended);
			const auto remaining = projected.distance - margin;
			if (!(remaining > 0.0f))
			{
				it = points.erase(it);
				continue;
			}

			const auto axial = std::fabs(projected.projection - distance);
			const auto radius = std::sqrt(remaining * remaining + axial * axial);
			const auto center_distance = (center - *it).length();
			const auto ratio = center_distance > 0.0f ? radius / center_distance : 1.0f;
			const auto fraction = std::clamp(std::min(ratio, max_scale), 0.25f, 0.9f);

			*it = interpolate(center, *it, fraction);
			++it;
		}
	}

	// skeet rage_safe_points.cpp build_safe_point_bounds: intersect the
	// side-axis support range of one hitbox across all hypothesis poses.
	// The returned points are the lowest/highest points that exist in
	// every hypothesis; their average is the skeet "safe" center point.
	inline bool build_safe_bounds(const vec3_t& eye, const vec3_t& center,
		const std::array<capsule_t, 3>& hypotheses, vec3_t& lower_out, vec3_t& upper_out)
	{
		const auto relative = center - eye;
		if (!(relative.length() > 0.0f))
			return false;

		const auto basis = basis_from_axis(normalize_skeet(relative, relative.length()));
		const auto opposite = basis.side * -1.0f;

		auto upper = 1.0f, lower = -1.0f;
		vec3_t upper_point{}, lower_point{};

		for (const auto& capsule : hypotheses)
		{
			if (!(capsule.radius > 0.0f))
				return false;

			const auto positive = support_point(capsule, basis.side, true);
			const auto negative = support_point(capsule, opposite, true);

			const auto first = positive - eye;
			const auto second = negative - eye;
			const auto first_length = first.length();
			const auto second_length = second.length();
			if (!(first_length > 0.0f) || !(second_length > 0.0f))
				return false;

			const auto high = first.dot(basis.side) / first_length;
			const auto low = second.dot(basis.side) / second_length;

			if (upper > high)
			{
				upper = high;
				upper_point = positive;
			}
			if (low > lower)
			{
				lower = low;
				lower_point = negative;
			}
		}

		if (upper == 1.0f || lower == -1.0f || lower >= upper)
			return false;

		lower_out = lower_point;
		upper_out = upper_point;
		return true;
	}

	// Closest points between the ray segment [start, end] and a capsule
	// axis segment. Writes the ray parameter of the closest point to
	// ray_fraction and returns the segment-to-segment distance.
	inline float closest_ray_capsule(const vec3_t& start, const vec3_t& end,
		const capsule_t& capsule, float& ray_fraction)
	{
		const auto ray_delta = end - start;
		const auto cap_delta = capsule.second - capsule.first;
		const auto rel = start - capsule.first;

		const auto a = ray_delta.dot(ray_delta);
		const auto e = cap_delta.dot(cap_delta);
		const auto f = cap_delta.dot(rel);
		const auto c = ray_delta.dot(rel);
		const auto b = ray_delta.dot(cap_delta);
		const auto denom = a * e - b * b;

		auto u = denom > 1.0e-12f ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
		auto v = e > 1.0e-12f ? std::clamp((b * u + f) / e, 0.0f, 1.0f) : 0.0f;

		// One alternating re-solve after clamping (Ericson segment-segment).
		if (a > 1.0e-12f)
			u = std::clamp((v * b - c) / a, 0.0f, 1.0f);
		if (e > 1.0e-12f)
			v = std::clamp((u * b + f) / e, 0.0f, 1.0f);

		ray_fraction = u;
		return ((start + ray_delta * u) - (capsule.first + cap_delta * v)).length();
	}

	// skeet rage_math.hpp
	inline constexpr float hitgroup_multipliers[16]{
		1.0f, 4.0f, 1.0f, 1.25f, 1.0f, 1.0f, 0.75f, 0.75f,
		1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f
	};

	inline float hitgroup_multiplier(int hitgroup)
	{
		return hitgroup_multipliers[static_cast<unsigned>(hitgroup) & 15u];
	}

	inline int shots_to_kill(int health, int damage)
	{
		if (damage <= 0)
			return INT_MAX;
		if (health <= 0)
			return 1;
		return std::max(1, (health - 1 + damage) / damage);
	}

	// skeet scanning.cpp minimum_multiplier: how large a hitgroup
	// multiplier a seed needs to count when it lands outside the aimed
	// hitgroup (single-record case in evaluate_rage_hitchance).
	inline float minimum_multiplier(int minimum_damage, int health, int damage, int hitgroup, bool is_taser)
	{
		if (is_taser)
			return 0.0f;

		const auto multiplier = hitgroup_multiplier(hitgroup);
		const auto base = static_cast<float>(damage) / multiplier;
		if (base == 0.0f)
			return multiplier;

		const auto required = std::max(static_cast<float>(minimum_damage),
			static_cast<float>(health) / static_cast<float>(shots_to_kill(health, damage)));
		return required / base;
	}
}
