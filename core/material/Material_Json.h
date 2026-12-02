/*
 * Material_Json.h
 * This file declares the reading of a material value (the value of a material parameter) from JSON, shared by the
 * descriptors that hold such values: the parameters of a material (see Material_Library) and the parameter defaults
 * of a shader (see Shader_Library). It is private to the Core: it includes nlohmann/json, a private dependency, so
 * only the Core's .cpp files include it, never a public header.
 */

#pragma once

#include "Material.h"

#include <optional>

#include <nlohmann/json.hpp>

namespace Material_Json
{
	// Converts a JSON value to a material value: a number is a float, a boolean is a bool, and an array of 2, 3, or
	// 4 numbers is a vector. Returns an empty optional if the value has another type
	std::optional<Material_Value> to_material_value(const nlohmann::json& value);
}
