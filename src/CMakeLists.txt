add_library(humno_setup STATIC
    cli.c
    config.c
    context.c
    expected.c
    key.c
    overlay.c
    packages.c
    probe.c
    probe_tree.c
    render.c
    report.c
    services.c
    settings.c
    snapshot.c
    system_files.c
    toml_text.c
)
target_include_directories(humno_setup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(humno_setup PUBLIC humno_core PRIVATE humno_warnings)

add_executable(humno-setup main.c)
target_link_libraries(humno-setup PRIVATE humno_setup humno_warnings)
