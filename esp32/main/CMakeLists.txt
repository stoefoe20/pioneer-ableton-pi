idf_component_register(SRCS "main.cpp" "net.cpp" "panel.cpp")
# Select the Ethernet scanner and the generated subnet-aware Link messenger.
target_include_directories(${COMPONENT_LIB} BEFORE PRIVATE
    "ethernet" "../vendor/bridge" "../vendor/link/include")
target_compile_definitions(${COMPONENT_LIB} PRIVATE LINK_ESP_TASK_CORE_ID=0)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-multichar -Wno-error=deprecated-declarations)
if(BRIDGE_PLATFORMIO)
    # pio_prepare.py generates this header in the selected environment.
    target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_BINARY_DIR}")
    return()
endif()
set(assets "${CMAKE_CURRENT_BINARY_DIR}/assets.inc")
set(web "${CMAKE_CURRENT_LIST_DIR}/../../link-panel/web")
set(packer "${CMAKE_CURRENT_LIST_DIR}/../panel.py")
add_custom_command(OUTPUT "${assets}"
    COMMAND "${PYTHON}" "${packer}" "${assets}"
    DEPENDS "${packer}" "${web}/panel.css" "${CMAKE_CURRENT_LIST_DIR}/../panel.js" "${web}/index.html"
    VERBATIM)
set_source_files_properties(panel.cpp PROPERTIES OBJECT_DEPENDS "${assets}")
target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
