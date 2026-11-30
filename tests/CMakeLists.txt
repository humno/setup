set(HUMNO_SETUP_TEST_SOURCES
    main.c
    support.c
    test_cli.c
    test_config.c
    test_context.c
    test_expected.c
    test_overlay.c
    machine_fixture.c
    test_packages.c
    test_services.c
    test_snapshot.c
    test_system_files.c
)

add_executable(humno-setup-tests ${HUMNO_SETUP_TEST_SOURCES})
target_link_libraries(humno-setup-tests PRIVATE humno_setup humno_core humno_fake_runner humno_utest humno_warnings)
target_compile_definitions(humno-setup-tests PRIVATE HUMNO_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    HUMNO_TEST_WORK="${CMAKE_CURRENT_BINARY_DIR}/work")
add_test(NAME unit COMMAND humno-setup-tests)

add_test(NAME version COMMAND humno-setup --version)
set_tests_properties(version PROPERTIES PASS_REGULAR_EXPRESSION "^humno-setup ${PROJECT_VERSION}")
