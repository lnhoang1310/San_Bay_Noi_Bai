idf_component_register(
SRCS 
"gw_san_bay_noi_bai.c"
"../component/network_manager/net_gsm.c"
"../component/network_manager/net_manage.c"
"../component/network_manager/net_update_fw.c"
"../component/storage/data_queue.c"
"../component/storage/fram.c"
"../component/storage/sd_card.c"
"../component/storage/sd_log.c"
"../component/cloud_manager/cloud_manager.c"
"../component/cloud_manager/ota.c"
"../component/core/crc.c"
"../component/core/device_id.c"
"../component/core/i2c_bus.c"
"../component/core/indicator.c"
"../component/core/utils.c"
"../component/core/uart_bus.c"
"../component/mesure_board_manager/mesure_board_manager.c"
"../component/mesure_board_manager/mesure_outermarker_protocol.c"
"../component/mesure_board_manager/mesure_sa500_protocol.c"
"../component/time_manager/ntp_time.c"
"../component/time_manager/rtc_pcf8563.c"

INCLUDE_DIRS 
"."
"../component/application"
"../component/network_manager"
"../component/storage"
"../component/espressif_esp_modem_1.1.0/include"
"../component/mesure_board_manager"
"../component/cloud_manager"
"../component/core"
"../component/time_manager"

EMBED_TXTFILES
"../component/embedded_files/update_fw.css"
"../component/embedded_files/update_fw.html"
"../component/embedded_files/update_fw.js"
)

# APP_FW_VERSION = PROJECT_VER o CMakeLists.txt goc (1 cho duy nhat de doi phien ban)
target_compile_definitions(${COMPONENT_LIB} PRIVATE APP_FW_VERSION="${PROJECT_VER}")