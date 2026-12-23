/*
 * NodeTest.cpp
 * This file contains the unit tests of the Node class that need no OpenGL context: which nodes of a hierarchy cast shadows.
 * What the renderer draws into the shadow maps needs geometry, and so a context: it is covered by driving the App.
 */

#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "core/Node.h"

namespace
{
	// A node without geometry (drawing it does nothing)
	class Test_Node : public Node
	{
	public:
		explicit Test_Node(const std::string& name) : Node(name, Node_Type::SHAPE_MODEL) {}

		void draw() const override {}
		void draw(const Shader& shader) const override {}
	};
} // namespace

TEST(NodeTest, ANodeCastsShadowsUnlessItIsSetNotTo)
{
	Test_Node node{ "node" };
	EXPECT_TRUE(node.get_is_shadow_caster());
	EXPECT_TRUE(node.casts_shadows());

	node.set_is_shadow_caster(false);
	EXPECT_FALSE(node.get_is_shadow_caster());
	EXPECT_FALSE(node.casts_shadows());

	node.set_is_shadow_caster(true);
	EXPECT_TRUE(node.casts_shadows());
}

TEST(NodeTest, ANodeThatCastsNoShadowsKeepsWhatIsInsideItFromCastingThem)
{
	const auto root   = std::make_shared<Test_Node>("root");
	const auto inner  = std::make_shared<Test_Node>("inner");
	const auto leaf   = std::make_shared<Test_Node>("leaf");
	const auto beside = std::make_shared<Test_Node>("beside");
	root->add_child(inner);
	inner->add_child(leaf);
	root->add_child(beside);

	// it covers every level below it, and nothing beside or above it
	inner->set_is_shadow_caster(false);
	EXPECT_FALSE(inner->casts_shadows());
	EXPECT_FALSE(leaf->casts_shadows());
	EXPECT_TRUE(root->casts_shadows());
	EXPECT_TRUE(beside->casts_shadows());

	inner->set_is_shadow_caster(true);
	root->set_is_shadow_caster(false);
	EXPECT_FALSE(leaf->casts_shadows());
	EXPECT_FALSE(beside->casts_shadows());
}

TEST(NodeTest, ANodeKeepsItsOwnShadowSettingInsideOneThatCastsNone)
{
	const auto group = std::make_shared<Test_Node>("group");
	const auto on    = std::make_shared<Test_Node>("on");
	const auto off   = std::make_shared<Test_Node>("off");
	group->add_child(on);
	group->add_child(off);
	off->set_is_shadow_caster(false);
	group->set_is_shadow_caster(false);
	EXPECT_TRUE(on->get_is_shadow_caster());
	EXPECT_FALSE(on->casts_shadows());

	// each one goes back to its own setting when the group casts shadows again, or when it leaves the group
	group->set_is_shadow_caster(true);
	EXPECT_TRUE(on->casts_shadows());
	EXPECT_FALSE(off->casts_shadows());

	group->set_is_shadow_caster(false);
	group->remove_child(on);
	EXPECT_TRUE(on->casts_shadows());
}
