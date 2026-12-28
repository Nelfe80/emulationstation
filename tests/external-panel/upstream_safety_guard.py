#!/usr/bin/env python3
"""Source-level guard for upstream safety backports, not a GUI smoke test."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class UpstreamSafetyGuard(unittest.TestCase):
    def test_quit_menu_is_dispatched_to_ui_thread(self):
        source = (ROOT / "es-app/src/services/HttpServerThread.cpp").read_text(encoding="utf-8")
        match = re.search(r'if\s*\(req\.has_param\("confirm"\)\s*&&\s*req\.get_param_value\("confirm"\)\s*==\s*"menu"\)\s*\{(.*?)\n\s*\}', source, re.S)
        self.assertIsNotNone(match)
        self.assertRegex(match.group(1), r'postToUiThread\s*\(\[win\]\s*\(\)\s*\{\s*GuiMenu::openQuitMenu_static\(win\)')
        self.assertNotIn("openQuitMenu_static(mWindow)", match.group(1))

    def test_legacy_http_launch_notifies_selection_on_ui_thread(self):
        source = (ROOT / "es-app/src/services/HttpServerThread.cpp").read_text(encoding="utf-8")
        start = source.index('mHttpServer->Post("/launch",')
        end = source.index('mHttpServer->Post("/input",', start)
        route = source[start:end]
        event = 'Scripting::fireEvent("game-selected", file->getSourceFileData()->getSystem()->getName(), file->getPath(), file->getName());'
        self.assertEqual(route.count(event), 1)
        self.assertRegex(route, r'if \(file->getFullPath\(\) == path \|\| file->getPath\(\) == path\)')
        self.assertRegex(route, r'postToUiThread\(\[w, file\]\(\) \{\s*w->cancelScreenSaver\(\);\s*//[^\n]*\n\s*' + re.escape(event) + r'\s*ViewController::get\(\)->launch\(file\);')
        caps = (ROOT / "es-app/src/services/HttpApi.cpp").read_text(encoding="utf-8")
        self.assertRegex(caps, r'writer.Key\("GameSelectedOnLaunch"\); writer.Bool\(true\);\s*if \(Scripting::externalApiEnabled\(\)\)')

    def test_legacy_http_launch_includes_real_group_parent_systems(self):
        source = (ROOT / "es-app/src/services/HttpServerThread.cpp").read_text(encoding="utf-8")
        start = source.index('mHttpServer->Post("/launch",')
        end = source.index('mHttpServer->Post("/input",', start)
        route = source[start:end]
        # Real parent systems can be both group and game systems.
        self.assertRegex(route, r'if \(system->isCollection\(\) \|\| !system->isGameSystem\(\)\)\s*continue;')
        self.assertNotIn("system->isGroupSystem()", route)
        self.assertIn("file->getFullPath() == path || file->getPath() == path", route)
        self.assertRegex(route, r'ViewController::get\(\)->launch\(file\);\s*\}\);\s*return;')
        systems = (ROOT / "es-app/src/SystemData.cpp").read_text(encoding="utf-8")
        self.assertRegex(systems, r'system->mIsGroupSystem = true;\s*system->mIsGameSystem = false;')

    def test_font_height_excludes_ascii_del(self):
        source = (ROOT / "es-core/src/resources/Font.cpp").read_text(encoding="utf-8")
        constructor = source[source.index("Font::Font("):source.index("Font::~Font(")]
        self.assertRegex(constructor, r'for\s*\(\s*unsigned int i = 32;\s*i < 127;\s*i\+\+\)\s*getGlyph\(i\);')
        self.assertNotRegex(constructor, r'i < 128')
        glyph = source[source.index("Font::Glyph* Font::getGlyph("):]
        self.assertRegex(glyph, r'if\s*\(glyphSize\.y\(\) > mMaxGlyphHeight && id >= 32 && id < 127\)\s*mMaxGlyphHeight = glyphSize\.y\(\);')
        self.assertNotIn("id >= 32 && id < 128", glyph)

    def test_carbon_group_templates_keep_classic_headers(self):
        parser = (ROOT / "es-core/src/ThemeData.cpp").read_text(encoding="utf-8")
        self.assertIn('name == "groupTemplate" && (std::string(root.name()) == "imagegrid" || std::string(root.name()) == "textlist")', parser)
        grid = (ROOT / "es-core/src/components/ImageGridComponent.h").read_text(encoding="utf-8")
        header = grid[grid.index("void ImageGridComponent<T>::ensureGroupText("):grid.index("Vector2i ImageGridComponent<T>::getVisibleRange(")]
        self.assertIn("GroupBinding binding(group.label, group.count);", header)
        self.assertIn("group.component->loadThemedChildren", header)
        self.assertIn('text->applyTheme(mTheme, mName, "gridgroup"', header)
        self.assertIn("text->setText(group.label);", header)
        self.assertEqual(header.count("std::make_shared<TextComponent>(mWindow)"), 1)
        self.assertNotRegex(grid, r'group\.text\b')
        self.assertIn("mGroups.clear(); // discard headers created with the previous theme", grid)

    def test_group_headers_use_menu_group_as_fallback(self):
        # The global group font/color are optional and local styles still win.
        for filename, start, end, local_style in (
            ("ImageGridComponent.h", "void ImageGridComponent<T>::ensureGroupText(", "Vector2i ImageGridComponent<T>::getVisibleRange(", '"gridgroup"'),
            ("TextListComponent.h", "void TextListComponent<T>::ensureGroupComponent(", "int TextListComponent<T>::toSourceIndex(", '"listgroup"'),
        ):
            with self.subTest(component=filename):
                source = (ROOT / "es-core/src/components" / filename).read_text(encoding="utf-8")
                body = source[source.index(start):source.index(end)]
                self.assertIn("auto theme = ThemeData::getMenuTheme();", body)
                self.assertIn("if (theme && theme->Group.visible)", body)
                self.assertIn("if (theme->Group.font != nullptr)", body)
                self.assertIn("if (theme->Group.color != 0)", body)
                self.assertIn("text->setFont(theme->Group.font);", body)
                self.assertIn("text->setColor(theme->Group.color);", body)
                self.assertLess(body.index("group.component->loadThemedChildren"), body.index("ThemeData::getMenuTheme()"))
                self.assertLess(body.index("text->setColor(theme->Group.color);"), body.index(local_style))
                self.assertLess(body.index("text->setFont(theme->Group.font);"), body.index(local_style))

    def test_composed_theme_templates_guard_recursive_imports_and_reload(self):
        parser = (ROOT / "es-core/src/ThemeData.cpp").read_text(encoding="utf-8")
        for marker in ("mTemplates.clear();", "mImportedDocs.clear();", "parseTemplates(root);", "theme->mTemplates = mTemplates;", "mImportedDocs.push_back(document)", "std::find(importStack.cbegin(), importStack.cend(), name)", "Unknown template", "expandNestedImports(container, importStack);"):
            self.assertIn(marker, parser)
        self.assertGreaterEqual(parser.count("getChildNodes(root)"), 2)

    def test_typed_template_import_preserves_default_and_override_rules(self):
        parser = (ROOT / "es-core/src/ThemeData.cpp").read_text(encoding="utf-8")
        method = parser[parser.index("bool ThemeData::buildImport("):parser.index("void ThemeData::expandNestedImports(")]
        # A template's type selects the imported XML element; old templates are containers.
        self.assertIn('container.set_name(source.attribute("type").as_string("container"));', method)
        self.assertIn('strcmp(attribute.name(), "name") != 0 && strcmp(attribute.name(), "type") != 0', method)
        self.assertLess(method.index("container.set_name("), method.index("for (pugi::xml_attribute attribute : importNode.attributes())"))
        self.assertIn('target.set_value(attribute.value());', method)
        self.assertIn("expandNestedImports(container, importStack);", method)

    def test_theme_expressions_resolve_multiple_conditions_with_progress_guard(self):
        source = (ROOT / "es-core/src/utils/MathExpr.cpp").read_text(encoding="utf-8")
        self.assertIn("while (evalxp.find('?') != std::string::npos)", source)
        self.assertIn("if (xp == nullptr)", source)
        self.assertIn("if (evalxp == previous)", source)

    def test_invalid_additional_config_does_not_abort_scan(self):
        source = (ROOT / "es-app/src/SystemData.cpp").read_text(encoding="utf-8")
        start = source.index("void SystemData::loadAdditionnalConfig(")
        end = source.index("bool SystemData::loadConfig(", start)
        method = source[start:end]
        for condition in ("res", "systemList"):
            match = re.search(r'if\s*\(!' + condition + r'\)\s*\{([^}]+)\}', method)
            self.assertIsNotNone(match)
            self.assertIn("continue;", match.group(1))
            self.assertNotIn("return;", match.group(1))


    def test_folder_media_prefers_image_with_thumbnail_fallback(self):
        source = (ROOT / "es-app/src/views/gamelist/DetailedContainer.cpp").read_text(encoding="utf-8")
        header = (ROOT / "es-app/src/views/gamelist/DetailedContainer.h").read_text(encoding="utf-8")
        signature = "createFolderGrid(Vector2f targetSize, const std::vector<std::string>& thumbs)"
        self.assertIn(signature, source)
        self.assertIn(signature, header)
        grid = source[source.index("void DetailedContainer::createFolderGrid("):source.index("void DetailedContainer::updateFolderViewAmbiantProperties(")]
        self.assertIn("image->setOrigin(0.5f, 0.5f);", grid)
        method = source[source.index("void DetailedContainer::updateDetailsForFolder("):]
        self.assertRegex(method, r"if \(!image\.empty\(\)\)\s*\{\s*thumbs\.push_back\(image\);")
        self.assertRegex(method, r"else if \(!thumbnail\.empty\(\)\)\s*\{\s*thumbs\.push_back\(thumbnail\);")
        self.assertRegex(method, r"if \(firstGameWithImage == nullptr\)\s*firstGameWithImage = firstGameWithThumbnail;")

    def test_signed_media_round_corners_keep_zero_disabled(self):
        for name in ("ImageComponent", "VideoVlcComponent"):
            with self.subTest(component=name):
                source = (ROOT / ("es-core/src/components/" + name + ".cpp")).read_text(encoding="utf-8")
                start = source.index("void " + name + "::updateRoundCorners()")
                body = source[start:]
                self.assertIn("mRoundCorners == 0 || Renderer::shaderSupportsCornerSize", body)
                self.assertIn("mTargetIsMin || mRoundCorners < 0", body)
                self.assertIn("std::abs(mRoundCorners)", body)
                self.assertIn("Renderer::createRoundRect(x, y, size_x, size_y, radius)", body)
                self.assertRegex(body, r"if \((?:std::abs\(mRoundCorners\) > 0|mRoundCorners != 0) && mRoundCornerStencil.size\(\) > 0\)")
                self.assertRegex(body, r"mVertices->cornerRadius = std::abs\(mRoundCorners\) < 1")

    def test_textlist_grouping_preserves_source_index_contract(self):
        source = (ROOT / "es-core/src/components/TextListComponent.h").read_text(encoding="utf-8")
        base = (ROOT / "es-core/src/components/IList.h").read_text(encoding="utf-8")
        self.assertIn("virtual std::vector<UserData> getObjects()", base)
        self.assertIn("std::vector<T> getObjects() override;", source)
        self.assertIn("return toSourceIndex(mCursor);", source)
        self.assertIn("return toSourceIndex(mLastCursor);", source)
        self.assertIn("positions[index].second", source)
        self.assertIn("objects.push_back(mEntries[position.second].object);", source)
        self.assertIn("return !mGroups.empty() ? mGroupedHeight : getRowHeight() * mEntries.size();", source)
        self.assertIn("mGroupBy.clear();", source)
        self.assertIn("mSortBy.clear();", source)
        self.assertIn("const float ry = getRowTop(i) - mCameraOffset;", source)

    def test_group_order_and_label_binding_guards(self):
        grouping = (ROOT / "es-core/src/components/ListGrouping.h").read_text(encoding="utf-8")
        self.assertIn("std::isfinite(value)", grouping)
        self.assertIn("if (a.isNumber != b.isNumber)", grouping)
        self.assertIn("return sourceIndex[a] < sourceIndex[b];", grouping)
        binding = (ROOT / "es-core/src/BindingManager.cpp").read_text(encoding="utf-8")
        for marker in ('"labelShort"', '"labelExtra"', '"labelNoIcons"', '"labelNoFavorite"'):
            self.assertIn(marker, binding)
        stringutil = (ROOT / "es-core/src/utils/StringUtil.cpp").read_text(encoding="utf-8")
        self.assertIn("const unsigned int character = chars2Unicode(mLabel, i);", stringutil)


    @unittest.skipUnless(shutil.which("g++"), "C++ compiler unavailable")
    def test_group_order_runs_production_sorting_code(self):
        # Isolate the header-only sorting algorithm from the GUI binding implementation.
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            (directory / "BindingManager.h").write_text("#pragma once\n#include <string>\nstruct BindableProperty {\n    BindableProperty() = default;\n    BindableProperty(const std::string&) {}\n    BindableProperty(int) {}\n    static BindableProperty Null;\n};\ninline BindableProperty BindableProperty::Null{};\nstruct IBindable {\n    virtual ~IBindable() = default;\n    virtual BindableProperty getProperty(const std::string&) = 0;\n    virtual std::string getBindableTypeName() = 0;\n};\n", encoding="utf-8")
            (directory / "test.cpp").write_text("#include \"ListGrouping.h\"\n#include <cassert>\nint main() {\n    using V = std::vector<int>;\n    assert(computeListOrder({}, {}, {}, true, false, {}, {}).empty());\n    assert((computeListOrder({}, {}, {2,0,1}, true, false, {}, {}) == V{1,2,0}));\n    assert((computeListOrder({\"B\",\"A\",\"B\",\"C\"}, {\"10\",\"2\",\"2\",\"\"}, {0,1,2,3}, true, false, {\"B\"}, {\"C\"}) == V{2,0,1,3}));\n    assert((computeListOrder({\"B\",\"A\",\"B\",\"C\"}, {\"10\",\"2\",\"2\",\"\"}, {0,1,2,3}, true, true, {\"B\"}, {\"C\"}) == V{0,2,1,3}));\n    assert((computeListOrder({\"A\",\"A\",\"A\"}, {\"10\",\"2\",\"\"}, {0,1,2}, true, false, {}, {}) == V{1,0,2}));\n    assert((computeListOrder({}, {\"10\",\"2\",\"Game 10\",\"Game 2\",\"\"}, {0,1,2,3,4}, true, false, {}, {}) == V{1,0,3,2,4}));\n    assert((computeListOrder({}, {\"10\",\"2\",\"Game 10\",\"Game 2\",\"\"}, {0,1,2,3,4}, true, true, {}, {}) == V{2,3,0,1,4}));\n    assert((computeListOrder({}, {\"same\",\"same\",\"same\"}, {3,0,1}, true, false, {}, {}) == V{1,2,0}));\n    assert(!makeListSortKey(\"1e9999\").isNumber);\n    assert(compareListSortKeys(makeListSortKey(\"-10\"),makeListSortKey(\"-2\")) < 0);\n    assert(compareListNatural(\"Game 2\",\"Game 10\") < 0);\n}\n", encoding="utf-8")
            executable = directory / "test-list-grouping"
            subprocess.run(
                ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                 "-I", str(directory), "-I", str(ROOT / "es-core/src/components"),
                 str(directory / "test.cpp"), "-o", str(executable)], check=True,
            )
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
