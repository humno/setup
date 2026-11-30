add_library(humno_setup STATIC
    carried.c
    cli.c
    config.c
    context.c
    expected.c
    key.c
    layout.c
    links.c
    overlay.c
    packages.c
    probe.c
    probe_tree.c
    render.c
    report.c
    services.c
    sessions.c
    settings.c
    snapshot.c
    system_files.c
    toml_text.c
)
target_include_directories(humno_setup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(humno_setup PUBLIC humno_core PRIVATE humno_warnings)

add_executable(humno-setup main.c)
if(WIN32)
    enable_language(RC)
    target_sources(humno-setup PRIVATE humno-setup.rc)
endif()
target_link_libraries(humno-setup PRIVATE humno_setup humno_warnings)
