/*
 * Material_Json.cpp
 * This file implements the reading of a material value (the value of a material parameter) from JSON, shared by the
 * descriptors that hold such values: the parameters of a material (see Material_Library) and the parameter defaults
 * of a shader (see Shader_Library).
 */

#include "Material_Json.h"

#include <algorithm>
#include <cstddef>

namespace Material_Json
{
	std::optional<Material_Value> to_material_value(const nlohmann::json& value)
	{
		if (value.is_boolean())
			return Material_Value{ value.get<bool>() };
		if (value.is_number())
			return Material_Value{ value.get<float>() };
		if (value.is_array() && value.size() >= 2 && value.size() <= 4 &&
			std::all_of(value.begin(), value.end(), [](const nlohmann::json& element) { return element.is_number(); }))
		{
			const auto component = [&value](std::size_t i) {
				return value[i].get<float>();
			};
			switch (value.size())
			{
				case 2: return Material_Value{ glm::vec2{ component(0), component(1) } };
				case 3: return Material_Value{ glm::vec3{ component(0), component(1), component(2) } };
				default: return Material_Value{ glm::vec4{ component(0), component(1), component(2), component(3) } };
			}
		}
		return std::nullopt;
	}
}
