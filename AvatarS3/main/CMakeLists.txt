set(shared "${CMAKE_CURRENT_LIST_DIR}/../../main")
idf_component_register(
    SRCS "app.c" "storage.c" "network.c"
         "${shared}/sys/j2me_vm.c" "${shared}/sys/j2me_net.c" "${shared}/sys/j2me_keys.c"
    INCLUDE_DIRS "." "${shared}"
    REQUIRES nano_j2me esp_http_server esp_http_client esp_wifi esp_timer
             esp_psram esp_driver_gpio bootloader_support json nvs_flash fatfs wear_levelling
    EMBED_TXTFILES "index.html")
target_compile_definitions(${COMPONENT_LIB} PRIVATE J2ME_INTERNAL_FLASH=1)
if(AVATAR_JAR)
    configure_file("${AVATAR_JAR}" "${CMAKE_CURRENT_BINARY_DIR}/default.jar" COPYONLY)
    target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_BINARY_DIR}/default.jar" BINARY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AVATAR_PRELOAD=1)
endif()
