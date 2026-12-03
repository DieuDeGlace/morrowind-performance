#include <components/files/conversion.hpp>
#include <components/shader/shadermanager.hpp>
#include <components/testing/util.hpp>

#include <algorithm>
#include <fstream>

#include <gtest/gtest.h>

namespace
{
    using namespace testing;
    using namespace Shader;

    struct ShaderManagerTest : Test
    {
        ShaderManager mManager;
        ShaderManager::DefineMap mDefines;

        ShaderManagerTest() { mManager.setShaderPath(TestingOpenMW::outputDir()); }

        template <class F>
        void withShaderFile(const std::string& content, F&& f)
        {
            withShaderFile("", content, std::forward<F>(f));
        }

        template <class F>
        void withShaderFile(const std::string& suffix, const std::string& content, F&& f)
        {
            auto subdir = std::filesystem::path("lib")
                / std::filesystem::path(
                    std::string(UnitTest::GetInstance()->current_test_info()->name()) + suffix + ".vert");
            auto path = TestingOpenMW::outputFilePathWithSubDir(subdir);
            {
                std::ofstream stream(path);
                stream << content;
                stream.close();
            }

            f(subdir);
        }
    };

    TEST_F(ShaderManagerTest, growing_shadow_reservation_keeps_other_slots_distinct)
    {
        mManager.setMaxTextureUnits(16);
        const int originalShadows = mManager.reserveGlobalTextureUnits(ShaderManager::Slot::ShadowMaps, 1);
        const int depth = mManager.reserveGlobalTextureUnits(ShaderManager::Slot::OpaqueDepthTexture);
        const int color = mManager.reserveGlobalTextureUnits(ShaderManager::Slot::OpaqueColorTexture);
        const int sky = mManager.reserveGlobalTextureUnits(ShaderManager::Slot::SkyTexture);
        const int shadows = mManager.reserveGlobalTextureUnits(ShaderManager::Slot::ShadowMaps, 4);
        for (const int other : { depth, color, sky })
            EXPECT_TRUE(other < shadows || other >= shadows + 4);
        EXPECT_EQ(depth, mManager.reserveGlobalTextureUnits(ShaderManager::Slot::OpaqueDepthTexture));
        EXPECT_EQ(color, mManager.reserveGlobalTextureUnits(ShaderManager::Slot::OpaqueColorTexture));
        EXPECT_EQ(sky, mManager.reserveGlobalTextureUnits(ShaderManager::Slot::SkyTexture));
        EXPECT_LE(mManager.getAvailableTextureUnits(), std::min({ depth, color, sky, shadows }));
        EXPECT_NE(originalShadows, shadows);
    }

    TEST_F(ShaderManagerTest, failed_shadow_growth_preserves_existing_reservations)
    {
        mManager.setMaxTextureUnits(8);
        const int shadows = mManager.reserveGlobalTextureUnits(ShaderManager::Slot::ShadowMaps, 2);
        const int depth = mManager.reserveGlobalTextureUnits(ShaderManager::Slot::OpaqueDepthTexture);
        const int available = mManager.getAvailableTextureUnits();
        EXPECT_THROW(mManager.reserveGlobalTextureUnits(ShaderManager::Slot::ShadowMaps, 7), std::runtime_error);
        EXPECT_EQ(shadows, mManager.reserveGlobalTextureUnits(ShaderManager::Slot::ShadowMaps, 2));
        EXPECT_EQ(depth, mManager.reserveGlobalTextureUnits(ShaderManager::Slot::OpaqueDepthTexture));
        EXPECT_EQ(available, mManager.getAvailableTextureUnits());
    }

    TEST_F(ShaderManagerTest, get_shader_with_empty_content_should_succeed)
    {
        const std::string content;

        withShaderFile(content, [this](const std::filesystem::path& templateName) {
            EXPECT_TRUE(mManager.getShader(Files::pathToUnicodeString(templateName)));
        });
    }

    TEST_F(ShaderManagerTest, get_shader_should_not_change_source_without_template_parameters)
    {
        const std::string content
            = "#version 120\n"
              "void main() {}\n";

        withShaderFile(content, [&](const std::filesystem::path& templateName) {
            const auto shader = mManager.getShader(Files::pathToUnicodeString(templateName), mDefines);
            ASSERT_TRUE(shader);
            EXPECT_EQ(shader->getShaderSource(), content);
        });
    }

    TEST_F(ShaderManagerTest, get_shader_should_replace_includes_with_content)
    {
        const std::string content0 = "void foo() {}\n";

        withShaderFile("_0", content0, [&](const std::filesystem::path& templateName0) {
            const std::string content1 =
                "#include \"" + Files::pathToUnicodeString(templateName0) + "\"\n"
                "void bar() { foo() }\n";

            withShaderFile("_1", content1, [&](const std::filesystem::path& templateName1) {
                const std::string content2 =
                    "#version 120\n"
                    "#include \"" + Files::pathToUnicodeString(templateName1) + "\"\n"
                    "void main() { bar() }\n";

                withShaderFile(content2, [&](const std::filesystem::path& templateName2) {
                    const auto shader = mManager.getShader(Files::pathToUnicodeString(templateName2), mDefines);
                    ASSERT_TRUE(shader);
                    const std::string expected
                        = "#version 120\n"
                          "#line 0 1\n"
                          "#line 0 2\n"
                          "void foo() {}\n"
                          "\n"
                          "#line 0 0\n"
                          "\n"
                          "void bar() { foo() }\n"
                          "\n"
                          "#line 1 0\n"
                          "\n"
                          "void main() { bar() }\n";
                    EXPECT_EQ(shader->getShaderSource(), expected);
                });
            });
        });
    }

    TEST_F(ShaderManagerTest, get_shader_should_replace_defines)
    {
        const std::string content
            = "#version 120\n"
              "#define FLAG @flag\n"
              "void main() {}\n";

        withShaderFile(content, [&](const std::filesystem::path& templateName) {
            mDefines["flag"] = "1";
            const auto shader = mManager.getShader(Files::pathToUnicodeString(templateName), mDefines);
            ASSERT_TRUE(shader);
            const std::string expected
                = "#version 120\n"
                  "#define FLAG 1\n"
                  "void main() {}\n";
            EXPECT_EQ(shader->getShaderSource(), expected);
        });
    }

    TEST_F(ShaderManagerTest, get_shader_should_expand_loop)
    {
        const std::string content
            = "#version 120\n"
              "@foreach index @list\n"
              "    varying vec4 foo@index;\n"
              "@endforeach\n"
              "void main() {}\n";

        withShaderFile(content, [&](const std::filesystem::path& templateName) {
            mDefines["list"] = "1,2,3";
            const auto shader = mManager.getShader(Files::pathToUnicodeString(templateName), mDefines);
            ASSERT_TRUE(shader);
            const std::string expected
                = "#version 120\n"
                  "    varying vec4 foo1;\n"
                  "    varying vec4 foo2;\n"
                  "    varying vec4 foo3;\n"
                  "\n"
                  "#line 5\n"
                  "void main() {}\n";
            EXPECT_EQ(shader->getShaderSource(), expected);
        });
    }

    TEST_F(ShaderManagerTest, get_shader_should_replace_loops_with_conditions)
    {
        const std::string content
            = "#version 120\n"
              "@foreach index @list\n"
              "    varying vec4 foo@index;\n"
              "@endforeach\n"
              "void main()\n"
              "{\n"
              "#ifdef BAR\n"
              "@foreach index @list\n"
              "    foo@index = vec4(1.0);\n"
              "@endforeach\n"
              "#elif BAZ\n"
              "@foreach index @list\n"
              "    foo@index = vec4(2.0);\n"
              "@endforeach\n"
              "#else\n"
              "@foreach index @list\n"
              "    foo@index = vec4(3.0);\n"
              "@endforeach\n"
              "#endif\n"
              "}\n";

        withShaderFile(content, [&](const std::filesystem::path& templateName) {
            mDefines["list"] = "1,2,3";
            const auto shader = mManager.getShader(Files::pathToUnicodeString(templateName), mDefines);
            ASSERT_TRUE(shader);
            const std::string expected
                = "#version 120\n"
                  "    varying vec4 foo1;\n"
                  "    varying vec4 foo2;\n"
                  "    varying vec4 foo3;\n"
                  "\n"
                  "#line 5\n"
                  "void main()\n"
                  "{\n"
                  "#ifdef BAR\n"
                  "    foo1 = vec4(1.0);\n"
                  "    foo2 = vec4(1.0);\n"
                  "    foo3 = vec4(1.0);\n"
                  "\n"
                  "#line 11\n"
                  "#elif BAZ\n"
                  "#line 12\n"
                  "    foo1 = vec4(2.0);\n"
                  "    foo2 = vec4(2.0);\n"
                  "    foo3 = vec4(2.0);\n"
                  "\n"
                  "#line 15\n"
                  "#else\n"
                  "#line 16\n"
                  "    foo1 = vec4(3.0);\n"
                  "    foo2 = vec4(3.0);\n"
                  "    foo3 = vec4(3.0);\n"
                  "\n"
                  "#line 19\n"
                  "#endif\n"
                  "#line 20\n"
                  "}\n";
            EXPECT_EQ(shader->getShaderSource(), expected);
        });
    }

    TEST_F(ShaderManagerTest, get_shader_should_fail_on_absent_template_parameters_in_single_line_comments)
    {
        const std::string content
            = "#version 120\n"
              "// #define FLAG @flag\n"
              "void main() {}\n";

        withShaderFile(content, [&](const std::filesystem::path& templateName) {
            EXPECT_FALSE(mManager.getShader(Files::pathToUnicodeString(templateName), mDefines));
        });
    }

    TEST_F(ShaderManagerTest, get_shader_should_fail_on_absent_template_parameter_in_multi_line_comments)
    {
        const std::string content
            = "#version 120\n"
              "/* #define FLAG @flag */\n"
              "void main() {}\n";

        withShaderFile(content, [&](const std::filesystem::path& templateName) {
            EXPECT_FALSE(mManager.getShader(Files::pathToUnicodeString(templateName), mDefines));
        });
    }

    // The ambient bounce term is only compiled into the lighting shader when the feature is on. Surface
    // shaders link the lighting code in as a separate unit, so build that unit by the name the link
    // directive uses. This checks that the include expands and that the uniforms the C++ side provides
    // are the ones the shader declares.
    class GlobalIlluminationShaderTest : public Test
    {
    protected:
        GlobalIlluminationShaderTest()
        {
            const std::filesystem::path shaders
                = std::filesystem::path{ OPENMW_PROJECT_SOURCE_DIR } / "files" / "shaders";
            mManager.setShaderPath(shaders);
        }

        static ShaderManager::DefineMap definesFor(bool enabled)
        {
            ShaderManager::DefineMap defines = Shader::getDefaultDefines();
            // The game adds the lighting settings to every shader at startup. Use the plain
            // configuration: per-object lights and no shadows.
            defines["lightingMethodClustered"] = "0";
            defines["useGPUShader4"] = "0";
            defines["maxLights"] = "8";
            defines["classicFalloff"] = "0";
            defines["forcePPL"] = "0";
            defines["globalIllumination"] = enabled ? "1" : "0";
            defines["giProbeCount"] = enabled ? "96" : "1";
            return defines;
        }

        osg::ref_ptr<osg::Shader> build(bool enabled)
        {
            return mManager.getShader(
                "lib/core/lighting_fragment_legacy.glsl", definesFor(enabled), osg::Shader::FRAGMENT);
        }

        ShaderManager mManager;
    };

    TEST_F(GlobalIlluminationShaderTest, disabled_compiles_the_bounce_lookup_out_of_the_lighting_shader)
    {
        const osg::ref_ptr<osg::Shader> shader = build(false);
        ASSERT_NE(shader, nullptr);
        const std::string& source = shader->getShaderSource();
        // The lookup stays in the source behind a preprocessor condition the driver removes, so the
        // setting must evaluate to "off" and no probe array may remain sized for real probes.
        EXPECT_NE(source.find("#if 0\n    // Bounced light from the surrounding probes."), std::string::npos);
        EXPECT_EQ(source.find("uniform float giProbes[96];"), std::string::npos);
    }

    TEST_F(GlobalIlluminationShaderTest, enabled_adds_the_bounce_lookup_and_its_uniforms)
    {
        const osg::ref_ptr<osg::Shader> shader = build(true);
        ASSERT_NE(shader, nullptr);
        const std::string& source = shader->getShaderSource();
        EXPECT_NE(source.find("#if 1\n    // Bounced light from the surrounding probes."), std::string::npos);
        EXPECT_NE(source.find("ambientLight += sampleGlobalIllumination(viewPos);"), std::string::npos);
        EXPECT_NE(source.find("uniform mat4 giViewToWorld;"), std::string::npos);
        EXPECT_NE(source.find("uniform float giProbes[96];"), std::string::npos);
        EXPECT_NE(source.find("uniform vec3 giOrigin;"), std::string::npos);
        EXPECT_NE(source.find("uniform vec3 giGridSize;"), std::string::npos);
        EXPECT_NE(source.find("uniform vec3 giCellSize;"), std::string::npos);
        // The template markers must all have been replaced, not left in the source.
        EXPECT_EQ(source.find("@giProbeCount"), std::string::npos);
        EXPECT_EQ(source.find("@globalIllumination"), std::string::npos);
    }
}
