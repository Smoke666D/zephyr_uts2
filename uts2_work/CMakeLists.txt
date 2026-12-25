# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)


list(APPEND DTS_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(uts2_work)

include(${ZEPHYR_BASE}/samples/subsys/usb/common/common.cmake)

target_compile_definitions(app PRIVATE 
    USE_FULL_ERROR_LIST=1
)

if(CONFIG_CAN)
    target_sources(app PRIVATE
        src/platform/deamons/fdcan.c        
        src/platform/SCPI/scpi_can.c        
    )
    # Если нужно, тут же можно добавить include-директории или defines:
     target_include_directories(app PRIVATE src/platform/SCPI)
endif()


file(GLOB SERVER_SRCS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/server/*.c")

target_sources(app PRIVATE
        src/platform/deamons/gpio_bus_ctrl.c               
        src/platform/deamons/uart.c     
        src/platform/SCPI/scpi_func.c                    
        src/platform/SCPI/scpi_uart.c               
        src/platform/SCPI/common.c      
        ${SERVER_SRCS}           
    )
target_include_directories(app PRIVATE src/platform/deamons)
target_include_directories(app PRIVATE src/platform/server)

if(BOARD STREQUAL "uts2_motherboard")
    add_subdirectory(src/uts2)
elseif(BOARD STREQUAL "iglax_x2")
    add_subdirectory(src/iglax2)
elseif(BOARD STREQUAL "igla4g")
    add_subdirectory(src/igla4g)
endif()

target_sources(app PRIVATE 
              
    src/main.c  
     ${APP_SOURCES} 
)

