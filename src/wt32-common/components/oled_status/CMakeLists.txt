# Status display for the WT32-ETH01 projects: an SH1107 128x128 OLED on I2C,
# the same display card as on SBC-3. Uses the MegaMono 8x16 font straight
# from src/fonts, so there's only one copy of it.
set(MEGA_SRC "${CMAKE_CURRENT_LIST_DIR}/../../..")

idf_component_register(SRCS "oled_status.c" "${MEGA_SRC}/fonts/megamono_8x16.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "${MEGA_SRC}/mega-dos/devices"
                       PRIV_REQUIRES esp_driver_i2c)
