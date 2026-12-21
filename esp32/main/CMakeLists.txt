idf_component_register(SRCS "main.cpp" "net.cpp")
# Override only the Link address scanner. Never advertise the Wi-Fi access point.
target_include_directories(${COMPONENT_LIB} BEFORE PRIVATE
    "ethernet" "../vendor/link/include")
target_compile_definitions(${COMPONENT_LIB} PRIVATE LINK_ESP_TASK_CORE_ID=0)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-multichar -Wno-error=deprecated-declarations)
