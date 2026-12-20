# Keep device builds independent of the desktop daemon, plugins and Python.
if(ANDROID OR IOS)
    find_package(Qt6 6.9 REQUIRED COMPONENTS Widgets Svg)
else()
    find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Svg)
endif()

add_library(preview-touch-ui STATIC src/touch/window.cpp src/touch/picture.cpp src/touch/read.cpp)
target_include_directories(preview-touch-ui PUBLIC src)
target_link_libraries(preview-touch-ui PUBLIC Qt6::Widgets Qt6::Svg)
if(MSVC)
    target_compile_options(preview-touch-ui PUBLIC /utf-8)
else()
    target_compile_options(preview-touch-ui PRIVATE -Wall -Wextra -Wpedantic)
endif()
qt_add_executable(asset-preview-touch WIN32 MACOSX_BUNDLE src/touch/main.cpp)
target_link_libraries(asset-preview-touch PRIVATE preview-touch-ui)
qt_add_resources(asset-preview-touch touch-icon PREFIX "/" FILES icon.svg)
math(EXPR _touch_version_code "1000000 * ${PROJECT_VERSION_MAJOR} + 1000 * ${PROJECT_VERSION_MINOR} + ${PROJECT_VERSION_PATCH}")
set_target_properties(asset-preview-touch PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Asset Preview"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.RaresKeY.AssetPreview.Touch"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    QT_ANDROID_PACKAGE_NAME "io.github.rareskey.assetpreview"
    QT_ANDROID_APP_NAME "Asset Preview"
    QT_ANDROID_VERSION_CODE "${_touch_version_code}"
    QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}")
if(ANDROID)
    set_target_properties(asset-preview-touch PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging/android"
        QT_ANDROID_APP_ICON "@mipmap/ic_launcher")
elseif(IOS)
    set(_icons "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Assets.xcassets")
    target_sources(asset-preview-touch PRIVATE "${_icons}")
    set_source_files_properties("${_icons}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(asset-preview-touch PROPERTIES
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "io.github.RaresKeY.AssetPreview.Touch")
endif()

if(NOT CMAKE_CROSSCOMPILING AND NOT ANDROID AND NOT IOS)
    include(CTest)
    if(BUILD_TESTING)
        find_package(Qt6 REQUIRED COMPONENTS Test)
        add_executable(touch-navigation tests/touch_navigation.cpp)
        target_link_libraries(touch-navigation PRIVATE preview-touch-ui Qt6::Test)
        qt_add_resources(touch-navigation touch-icon PREFIX "/" FILES icon.svg)
        add_test(NAME touch-navigation COMMAND touch-navigation)
        add_test(NAME touch-navigation-hidpi COMMAND touch-navigation)
        set_tests_properties(touch-navigation touch-navigation-hidpi PROPERTIES TIMEOUT 40
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        set_property(TEST touch-navigation-hidpi APPEND PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=2")
    endif()
endif()
