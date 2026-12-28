# Release packaging: application icon, macOS Info.plist and install rules for
# the redistributable archives built by CI (see docs/dev/PLATFORMS.md).
# No game data is ever installed.
#
#   cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DGT3R_FETCH_SDL=ON
#   cmake --build build-release --target gt3r gt3tool
#   cmake --install build-release --prefix dist

set(GT3R_PACKAGING_DIR ${CMAKE_SOURCE_DIR}/packaging)

if(TARGET gt3r AND IOS)
  # An asset catalog with the single 1024 px icon (Xcode makes every size from it). It is a
  # directory source, so it is written at configure time; Xcode's actool compiles it.
  set(_xcassets ${CMAKE_BINARY_DIR}/gt3r-ios.xcassets)
  configure_file(${GT3R_PACKAGING_DIR}/icon.png ${_xcassets}/AppIcon.appiconset/icon.png COPYONLY)
  file(WRITE ${_xcassets}/Contents.json "{\"info\": {\"author\": \"xcode\", \"version\": 1}}\n")
  file(WRITE ${_xcassets}/AppIcon.appiconset/Contents.json
    "{\"images\": [{\"filename\": \"icon.png\", \"idiom\": \"universal\", \"platform\": \"ios\",\n"
    "  \"size\": \"1024x1024\"}],\n"
    " \"info\": {\"author\": \"xcode\", \"version\": 1}}\n")
  target_sources(gt3r PRIVATE ${_xcassets})
  set_source_files_properties(${_xcassets} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(gt3r PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST ${GT3R_PACKAGING_DIR}/Info-iOS.plist.in
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon)
elseif(TARGET gt3r AND APPLE)
  # .icns generated from packaging/icon.png with the macOS tools.
  set(_iconset ${CMAKE_BINARY_DIR}/gt3r.iconset)
  set(_icns ${CMAKE_BINARY_DIR}/gt3r.icns)
  set(_icon_cmds)
  foreach(sz 16 32 128 256 512)
    math(EXPR sz2 "${sz} * 2")
    list(APPEND _icon_cmds
      COMMAND sips -z ${sz} ${sz} ${GT3R_PACKAGING_DIR}/icon.png --out ${_iconset}/icon_${sz}x${sz}.png > /dev/null
      COMMAND sips -z ${sz2} ${sz2} ${GT3R_PACKAGING_DIR}/icon.png --out ${_iconset}/icon_${sz}x${sz}@2x.png > /dev/null)
  endforeach()
  add_custom_command(OUTPUT ${_icns}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_iconset}
    ${_icon_cmds}
    COMMAND iconutil -c icns ${_iconset} -o ${_icns}
    DEPENDS ${GT3R_PACKAGING_DIR}/icon.png
    COMMENT "Building gt3r.icns")
  target_sources(gt3r PRIVATE ${_icns})
  set_source_files_properties(${_icns} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set(GT3R_PLIST_URL_TYPES "")
  if(GT3R_DISCORD_STATUS) # Discord starts the game for a Join through discord-<application id> (app/presence.h)
    set(GT3R_PLIST_URL_TYPES "	<key>CFBundleURLTypes</key>
	<array>
		<dict>
			<key>CFBundleURLName</key>
			<string>Discord Join</string>
			<key>CFBundleURLSchemes</key>
			<array>
				<string>discord-1570301497529344040</string>
			</array>
		</dict>
	</array>")
  endif()
  set_target_properties(gt3r PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST ${GT3R_PACKAGING_DIR}/Info.plist.in
    MACOSX_BUNDLE_ICON_FILE gt3r.icns
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
elseif(TARGET gt3r AND WIN32)
  # The icon, and the name and version Explorer shows (gt3r.rc.in).
  configure_file(${GT3R_PACKAGING_DIR}/gt3r.rc.in ${CMAKE_BINARY_DIR}/generated/gt3r.rc @ONLY)
  target_sources(gt3r PRIVATE ${CMAKE_BINARY_DIR}/generated/gt3r.rc)
elseif(TARGET gt3r)
  # Linux and other desktops: the window's own icon (set_window_icon in src/app/app.cpp), compiled in. An extracted
  # archive registers no .desktop file, so without it the window and taskbar show a generic icon.
  set(_window_icon_src ${CMAKE_BINARY_DIR}/generated/window_icon_data.cpp)
  add_custom_command(OUTPUT ${_window_icon_src}
    COMMAND ${CMAKE_COMMAND} -DOUT=${_window_icon_src} -DNAMESPACE=gt3r::icon_data
            -DNAMES=kWindowIcon -DFILES=${GT3R_PACKAGING_DIR}/icon_256.png
            -P ${CMAKE_SOURCE_DIR}/cmake/EmbedFiles.cmake
    DEPENDS ${GT3R_PACKAGING_DIR}/icon_256.png ${CMAKE_SOURCE_DIR}/cmake/EmbedFiles.cmake
    COMMENT "Embedding the window icon"
    VERBATIM)
  target_sources(gt3r PRIVATE ${_window_icon_src})
  target_compile_definitions(gt3r PRIVATE GT3R_WINDOW_ICON=1)
endif()

if(ANDROID OR IOS) # (packaged by Gradle, or installed from Xcode by each builder)
  return()
endif()

set(_tools)
if(TARGET gt3tool AND GT3R_PACKAGE_TOOLS)
  set(_tools gt3tool)
endif()

if(APPLE)
  install(TARGETS gt3r BUNDLE DESTINATION .)
  if(_tools)
    install(TARGETS ${_tools} RUNTIME DESTINATION .)
  endif()
  install(FILES ${GT3R_PACKAGING_DIR}/README-mac.txt DESTINATION . RENAME "Read me first.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/THIRD-PARTY-NOTICES.md DESTINATION Licenses RENAME "Third-party notices.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/LICENSE DESTINATION Licenses RENAME "GT3 Race Edition and GT3 Revisited.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/src/gt4r/LICENSE DESTINATION Licenses RENAME "GT4 Revisited.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/barlow/OFL.txt DESTINATION Licenses RENAME "Barlow font.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/promptfont/OFL.txt DESTINATION Licenses RENAME "PromptFont.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/michroma/OFL.txt DESTINATION Licenses RENAME "Michroma font.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/glslang/LICENSE.txt DESTINATION Licenses RENAME "glslang.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/spirv-cross/LICENSE DESTINATION Licenses RENAME "SPIRV-Cross.txt")
  # The app under the game's name, sealed with an ad-hoc signature (no Apple account needed). The
  # linker signs only the executable; without sealing the bundle's resources the
  # signature is invalid and macOS calls a downloaded copy "damaged" instead of
  # offering Open Anyway (packaging/README-mac.txt).
  install(CODE "set(_app \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/GT3 Race Edition.app\")
    file(REMOVE_RECURSE \"\${_app}\")
    file(RENAME \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/gt3r.app\" \"\${_app}\")
    execute_process(COMMAND codesign --force --deep --sign - \"\${_app}\" RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR \"codesign (ad-hoc) of the app failed\")
    endif()")
elseif(WIN32)
  install(TARGETS gt3r ${_tools} RUNTIME DESTINATION .)
  # SDL3.dll (GT3R_SDL_SHARED) and any other DLLs the game links.
  install(FILES $<TARGET_RUNTIME_DLLS:gt3r> DESTINATION .)
  if(GT3R_ANGLE_DIR) # ANGLE for the OpenGL ES renderer (CMakeLists.txt)
    install(FILES ${GT3R_ANGLE_FILES} ${GT3R_ANGLE_DIR}/LICENSE-ANGLE.txt DESTINATION .)
  endif()
  if(GT3R_OPENXR_LOADER) # VR builds (cmake/Dependencies.cmake)
    install(FILES ${GT3R_OPENXR_LOADER} DESTINATION .)
    install(FILES ${CMAKE_SOURCE_DIR}/third_party/openxr/LICENSE DESTINATION . RENAME LICENSE-OpenXR.txt)
  endif()
  # As the Mac's package: a read-me, the licenses in their own folder, the game under its own name.
  install(FILES ${GT3R_PACKAGING_DIR}/README-windows.txt DESTINATION . RENAME "Read me first.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/THIRD-PARTY-NOTICES.md DESTINATION Licenses RENAME "Third-party notices.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/LICENSE DESTINATION Licenses RENAME "GT3 Race Edition and GT3 Revisited.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/src/gt4r/LICENSE DESTINATION Licenses RENAME "GT4 Revisited.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/barlow/OFL.txt DESTINATION Licenses RENAME "Barlow font.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/promptfont/OFL.txt DESTINATION Licenses RENAME "PromptFont.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/michroma/OFL.txt DESTINATION Licenses RENAME "Michroma font.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/glslang/LICENSE.txt DESTINATION Licenses RENAME "glslang.txt")
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/spirv-cross/LICENSE DESTINATION Licenses RENAME "SPIRV-Cross.txt")
  install(CODE "file(RENAME \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/gt3r.exe\"
    \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/GT3 Race Edition.exe\")")
else()
  include(GNUInstallDirs)
  install(TARGETS gt3r ${_tools} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES ${GT3R_PACKAGING_DIR}/gt3r.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES ${GT3R_PACKAGING_DIR}/icon.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/1024x1024/apps
          RENAME gt3r.png)
  install(FILES ${CMAKE_SOURCE_DIR}/README.md ${CMAKE_SOURCE_DIR}/LICENSE
          ${CMAKE_SOURCE_DIR}/THIRD-PARTY-NOTICES.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/gt3r)
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/barlow/OFL.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/gt3r
          RENAME Barlow-OFL.txt)
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/promptfont/OFL.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/gt3r
          RENAME PromptFont-OFL.txt)
  install(FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/michroma/OFL.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/gt3r
          RENAME Michroma-OFL.txt)
endif()
