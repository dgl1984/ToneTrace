set(SOURCE_FILES
  "CMakeLists.txt"
  "CMakePresets.json"
  "VERSION"
  "README.md"
  "MANUAL.md"
  "DESIGN.md"
  "GUI_DESIGN.md"
  "CHANGELOG.md"
  "RELEASE_NOTES.md"
  "RELEASING.md"
  "CONTRIBUTING.md"
  "TESTING.md"
  "SECURITY.md"
  "LICENSE"
  ".gitignore"
  ".gitattributes"
  "build_all_windows.bat"
  "BUILD_MACOS.sh"
  "HANDOFF.md"
  "third_party/nvda/license.txt"
  "third_party/nvda/readme.md"
  "third_party/nvda/nvdaControllerClient.dll")
foreach(SOURCE_DIRECTORY IN ITEMS include src tests tools plugins cmake .github scripts)
  if(IS_DIRECTORY "${SOURCE_ROOT}/${SOURCE_DIRECTORY}")
    file(GLOB_RECURSE DIRECTORY_FILES LIST_DIRECTORIES false RELATIVE "${SOURCE_ROOT}"
      "${SOURCE_ROOT}/${SOURCE_DIRECTORY}/*")
    # The authoritative list describes source, not local build state. Exclude
    # generated build trees, fetched dependencies, caches, and packaged output
    # so a manifest made beside a working build tree still matches a clean
    # source archive.
    list(FILTER DIRECTORY_FILES EXCLUDE REGEX
      "/(build[^/]*|__pycache__|_deps|deps|CMakeFiles|\\.git|\\.vs|\\.cache|dist|out|visual-snapshots|publish-[^/]*|release-[^/]*)(/|$)")
    list(FILTER DIRECTORY_FILES EXCLUDE REGEX
      "/(CMakeCache\\.txt|cmake_install\\.cmake|AUDIT_STATE\\.md|Thumbs\\.db|\\.DS_Store|\\$out)$")
    list(FILTER DIRECTORY_FILES EXCLUDE REGEX
      "\\.(pyc|exe|dll|lib|pdb|obj|ilk|exp|log|zip|sha256|tmp)$")
    list(APPEND SOURCE_FILES ${DIRECTORY_FILES})
  endif()
endforeach()
list(REMOVE_DUPLICATES SOURCE_FILES)
list(SORT SOURCE_FILES)
set(SOURCE_ENTRIES)
foreach(REL IN LISTS SOURCE_FILES)
  file(SHA256 "${SOURCE_ROOT}/${REL}" DIGEST)
  list(APPEND SOURCE_ENTRIES "${DIGEST}  ${REL}")
endforeach()
