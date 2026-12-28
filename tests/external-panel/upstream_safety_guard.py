#!/usr/bin/env python3
"""Source-level guard for upstream safety backports, not a GUI smoke test."""
from pathlib import Path
import re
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
        self.assertIn('name == "groupTemplate" && std::string(root.name()) == "imagegrid"', parser)
        grid = (ROOT / "es-core/src/components/ImageGridComponent.h").read_text(encoding="utf-8")
        header = grid[grid.index("void ImageGridComponent<T>::ensureGroupText("):grid.index("Vector2i ImageGridComponent<T>::getVisibleRange(")]
        self.assertIn("GroupBinding binding(group.label, group.count);", header)
        self.assertIn("group.component->loadThemedChildren", header)
        self.assertIn('text->applyTheme(mTheme, mName, "gridgroup"', header)
        self.assertIn("text->setText(group.label);", header)
        self.assertEqual(header.count("std::make_shared<TextComponent>(mWindow)"), 1)
        self.assertNotRegex(grid, r'group\.text\b')
        self.assertIn("mGroups.clear(); // discard headers created with the previous theme", grid)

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


if __name__ == "__main__":
    unittest.main()
