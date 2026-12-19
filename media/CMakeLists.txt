
add_subdirectory(fonts)
add_subdirectory(inf)
add_subdirectory(nls)
add_subdirectory(sdb)
add_subdirectory(sounds)
add_subdirectory(themes)
add_subdirectory(winmetadata)

add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/drivers/etc/hosts DESTINATION reactos/system32/drivers/etc FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/drivers/etc/networks DESTINATION reactos/system32/drivers/etc FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/drivers/etc/protocol DESTINATION reactos/system32/drivers/etc FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/drivers/etc/services DESTINATION reactos/system32/drivers/etc FOR all)

add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/systemcompatible.manifest DESTINATION reactos/winsxs/manifests FOR all)

# Raspberry Pi boot firmware for Setup: a disk it prepares gets these in the
# root of its EFI system partition, so the Pi's EEPROM bootloader can start
# from it (see InstallRpiFirmwareFiles in base/setup/lib/efiboot.c).
if(ARCH STREQUAL "arm64" AND NOT SPACEMIT_K1_SUPPORT AND NOT STARFIVE_JH7110_SUPPORT AND NOT BOOTLOADER_OFW)
    file(GLOB _rpi_setup_firmware ${CMAKE_CURRENT_SOURCE_DIR}/boot/rpi/*)
    foreach(_rpi_file ${_rpi_setup_firmware})
        if(NOT IS_DIRECTORY ${_rpi_file})
            add_cd_file(FILE ${_rpi_file} DESTINATION reactos/Boot/RPI NO_CAB FOR all)
        endif()
    endforeach()
    file(GLOB _rpi_setup_overlays ${CMAKE_CURRENT_SOURCE_DIR}/boot/rpi/overlays/*)
    foreach(_rpi_file ${_rpi_setup_overlays})
        if(NOT IS_DIRECTORY ${_rpi_file})
            add_cd_file(FILE ${_rpi_file} DESTINATION reactos/Boot/RPI/overlays NO_CAB FOR all)
        endif()
    endforeach()
endif()
