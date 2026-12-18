idf_component_register(SRCS "usb_host_vcp.cpp"
                    INCLUDE_DIRS "include"
                    REQUIRES usb_host_cdc_acm) # Local change: the vendored driver
