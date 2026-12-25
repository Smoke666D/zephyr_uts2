target_include_directories(app PRIVATE 
    ${CMAKE_SOURCE_DIR}/src  
    ${CMAKE_SOURCE_DIR}/src/igla4g/spci_interface
    ${CMAKE_SOURCE_DIR}/src/igla4g/app
    ${CMAKE_SOURCE_DIR}/src/igla4g    
    ${CMAKE_SOURCE_DIR}/src/lib/scpi/libscpi/inc
)

file(GLOB_RECURSE APP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/igla4g/*.c"       
    "${CMAKE_SOURCE_DIR}/src/lib/scpi/libscpi/src/*.c"
    "${CMAKE_SOURCE_DIR}/src/igla4g/spci_interface/*.c"
    "${CMAKE_SOURCE_DIR}/src/igla4g/app/*.c"
)

target_sources(app PRIVATE ${APP_SOURCES})
