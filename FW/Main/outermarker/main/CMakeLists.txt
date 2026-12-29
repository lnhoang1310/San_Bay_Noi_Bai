idf_component_register(
SRCS 
"outermarker.c"
"../component/core/crc.c"
"../component/core/device_id.c"
"../component/core/indicator.c"
"../component/core/uart_bus.c"
"../component/core/utils.c"
"../component/gw_manager/gw_manager.c"
"../component/gw_manager/gw_protocol.c"
"../component/mesure_manager/mesure_manager.c"
"../component/net_manager/net_manager.c"
"../component/net_manager/net_update_fw.c"

INCLUDE_DIRS 
"."
"../component/core"
"../component/gw_manager"
"../component/mesure_manager"
"../component/net_manager"

EMBED_TXTFILES 
"../component/embedded_files/update_fw.html"
"../component/embedded_files/update_fw.js"
"../component/embedded_files/update_fw.css"
)