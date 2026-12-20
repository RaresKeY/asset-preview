# macdeployqt handles the Qt frameworks. Redirect the executable's direct
# Markdown dependency before Qt performs its final ad-hoc signing pass.
set(contents "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/Asset Preview.app/Contents")
set(binary "${contents}/MacOS/Asset Preview")
set(library "${contents}/Frameworks/libmd4c.dylib")
execute_process(COMMAND otool -L "${binary}" OUTPUT_VARIABLE linked COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCH "[\t ]([^\n\t]*/libmd4c(\\.[0-9]+)*\\.dylib) \\(compatibility version" match "${linked}")
if(NOT match)
    message(FATAL_ERROR "Cannot identify the Markdown dependency of ${binary}")
endif()
set(original "${CMAKE_MATCH_1}")
execute_process(COMMAND install_name_tool -change "${original}"
    "@executable_path/../Frameworks/libmd4c.dylib" "${binary}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND install_name_tool -id "@rpath/libmd4c.dylib" "${library}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND codesign --force --sign - "${library}" COMMAND_ERROR_IS_FATAL ANY)
