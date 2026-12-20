# Stage a development copy. The build-tree app keeps its original load paths.
install(TARGETS asset-preview-server BUNDLE DESTINATION .)
set(contents "Asset Preview.app/Contents")
install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION "${contents}/Resources")
install(FILES vendored/THIRD_PARTY_NOTICES.md DESTINATION "${contents}/Resources/vendored")

if(MD4C_LIBRARY MATCHES "\\.dylib$")
    # Install the library itself, never a symlink back into the build machine.
    file(REAL_PATH "${MD4C_LIBRARY}" md4c_dylib)
    install(FILES "${md4c_dylib}" DESTINATION "${contents}/Frameworks" RENAME libmd4c.dylib)
    install(SCRIPT "${CMAKE_CURRENT_LIST_DIR}/MacMarkdown.cmake")
endif()

# Qt can infer the Cocoa plugin from the GUI target. Thumbnail children
# select offscreen explicitly and SVG support is loaded through plugins.
set(extra_modules "")
foreach(plugin IN ITEMS QOffscreenIntegrationPlugin QSvgPlugin QSvgIconPlugin)
    # Split Qt installations can put SVG plugins in a separate prefix.
    if(NOT TARGET Qt6::${plugin})
        find_package(Qt6${plugin} QUIET CONFIG PATH_SUFFIXES lib/cmake/Qt6Gui)
    endif()
    if(TARGET Qt6::${plugin})
        get_target_property(kind Qt6::${plugin} QT_PLUGIN_TYPE)
        set(directory "${contents}/PlugIns/${kind}")
        install(FILES "$<TARGET_FILE:Qt6::${plugin}>" DESTINATION "${directory}")
        string(APPEND extra_modules " \"${directory}/$<TARGET_FILE_NAME:Qt6::${plugin}>\"")
    endif()
endforeach()
qt6_generate_deploy_script(
    TARGET asset-preview-server
    OUTPUT_SCRIPT deploy_script
    CONTENT "
qt6_deploy_runtime_dependencies(
    EXECUTABLE \"$<TARGET_FILE_NAME:asset-preview-server>.app\"
    ADDITIONAL_MODULES${extra_modules}
)
")
install(SCRIPT "${deploy_script}")
