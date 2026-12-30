# Lin Passport application. Set PP_SELFTEST=1 in the environment to build the
# habit check-in persistence self-test (see main.c); never set it for a
# release image.
idf_component_register(
    SRCS "main.c"
         "pp_audio.c"
         "pp_blob.c"
         "pp_clock.c"
         "pp_gateway.c"
         "pp_habit.c"
         "pp_nav.c"
         "pp_netcfg.c"
         "pp_net.c"
         "pp_pcm.c"
         "pp_profile.c"
         "pp_qr.c"
         "pp_session.c"
         "pp_store.c"
         "pp_ui.c"
         "third_party/qrcodegen/qrcodegen.c"
    INCLUDE_DIRS "."
                 "third_party/qrcodegen"
    REQUIRES bsp esp_event esp_http_server esp_netif esp_timer esp_wifi lwip nvs_flash json
)

if("$ENV{PP_SELFTEST}" STREQUAL "1")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PP_SELFTEST=1)
endif()
