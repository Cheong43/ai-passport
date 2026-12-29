idf_component_register(
    SRCS "main.c"
         "pp_audio.c"
         "pp_blob.c"
         "pp_gateway.c"
         "pp_heatmap.c"
         "pp_heatmap_sync.c"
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
    REQUIRES bsp esp_event esp_http_client esp_http_server esp_netif esp_timer esp_wifi
             nvs_flash json
)
