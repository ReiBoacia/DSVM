cmake_minimum_required(VERSION 3.22)
project(DSVM VERSION 1.1.0 LANGUAGES C)
set(DSVM_DISPLAY_VERSION "v${PROJECT_VERSION}")

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "DSVM requires a 64-bit Windows x86-64 target.")
endif()
include(CheckCSourceCompiles)
check_c_source_compiles("#if !defined(_M_X64) && !defined(__x86_64__)\n#error x86-64 required\n#endif\nint main(void){return 0;}" DSVM_TARGET_X64)
if(NOT DSVM_TARGET_X64)
    message(FATAL_ERROR "Select an x86-64 toolchain.")
endif()
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
    add_compile_options(/W4 /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -finput-charset=UTF-8)
endif()

add_library(dsvm_core STATIC src/core/storage.c src/platform/windows/volumes.c
    src/platform/windows/path.c src/platform/windows/privacy.c src/scanner/scan.c src/analyzer/directories.c src/platform/windows/metadata.c
    src/analyzer/inventory.c src/analyzer/classification.c src/analyzer/large.c
    src/duplicate/duplicates.c src/cleanup/catalog.c src/cleanup/rules.c src/cleanup/providers.c
    src/cleanup/detect.c src/cleanup/accounting.c)
target_link_libraries(dsvm_core PUBLIC bcrypt shell32 ole32 uuid shlwapi)
target_include_directories(dsvm_core PUBLIC include PRIVATE src/core)
add_library(dsvm_sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories(dsvm_sqlite PUBLIC third_party/sqlite)
target_compile_definitions(dsvm_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0 SQLITE_TEMP_STORE=2)
if(MSVC)
    target_compile_options(dsvm_sqlite PRIVATE /W0 /bigobj)
else()
    target_compile_options(dsvm_sqlite PRIVATE -w)
endif()
add_library(dsvm_history STATIC src/history/database.c src/history/save.c src/history/compare.c src/history/query.c)
target_compile_definitions(dsvm_history PRIVATE DSVM_HISTORY_VERSION="${DSVM_DISPLAY_VERSION}")
target_include_directories(dsvm_history PUBLIC include PRIVATE src/core)
target_link_libraries(dsvm_history PUBLIC dsvm_core PRIVATE dsvm_sqlite)
add_library(dsvm_index STATIC src/index/index.c src/index/database.c src/index/rows.c src/index/journal.c)
target_include_directories(dsvm_index PUBLIC include PRIVATE src/core)
target_link_libraries(dsvm_index PUBLIC dsvm_history PRIVATE dsvm_sqlite advapi32)
add_library(dsvm_automation STATIC src/automation/schedule.c src/automation/model.c
    src/automation/store.c src/automation/worker.c)
target_include_directories(dsvm_automation PUBLIC include PRIVATE src/core)
target_link_libraries(dsvm_automation PUBLIC dsvm_index)
enable_language(RC)
add_executable(DSVM-CLI src/gui/version.rc src/cli/main.c src/cli/index.c src/cli/analysis.c src/cli/history.c src/cli/cleanup.c)
target_link_libraries(DSVM-CLI PRIVATE dsvm_automation)
target_compile_definitions(DSVM-CLI PRIVATE DSVM_VERSION_W=L"${DSVM_DISPLAY_VERSION}")
add_library(dsvm_gui STATIC src/gui/settings.c src/gui/recent.c src/gui/surface.c src/gui/theme.c src/gui/tasks.c
    src/gui/product.c src/gui/navigation.c src/gui/report.c src/gui/report_ui.c src/gui/report_rows.c
    src/gui/index_ui.c src/gui/automation.c src/gui/semantic_job.c src/gui/semantic_view.c src/gui/semantic_table.c src/gui/semantic_detail.c src/gui/automation_page.c src/gui/automation_dialog.c src/gui/automation_shell.c
    src/gui/hub.c src/gui/overview.c src/gui/breakdown.c src/gui/ledger.c src/gui/drawer.c
    src/gui/render.c src/gui/pages.c src/gui/hardware.c src/gui/visual.c src/gui/window.c src/gui/view_model.c src/gui/workspace.c
    src/gui/browser.c src/gui/dialogs.c src/gui/history_ui.c src/gui/history_page.c src/gui/cleanup_page.c src/gui/cache_estimate.c src/gui/cache_panel.c)
target_link_libraries(dsvm_gui PUBLIC dsvm_automation dwmapi comdlg32 gdi32 msimg32 user32 advapi32 comctl32 shlwapi uxtheme PRIVATE dsvm_sqlite)
target_include_directories(dsvm_gui PUBLIC src/gui PRIVATE src/core)
target_compile_definitions(dsvm_gui PUBLIC DSVM_TAG_W=L"v${PROJECT_VERSION}" PRIVATE DSVM_VERSION_W=L"${DSVM_DISPLAY_VERSION}")
set_property(SOURCE src/gui/app.rc APPEND PROPERTY OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/src/gui/dsvm.ico;${PROJECT_SOURCE_DIR}/src/gui/report.rc;${PROJECT_SOURCE_DIR}/src/gui/version.rc;${PROJECT_SOURCE_DIR}/src/gui/semantic.rc")
add_executable(DSVM WIN32 src/gui/main.c src/gui/app.rc)
target_link_libraries(DSVM PRIVATE dsvm_gui)
if(MSVC)
    target_link_options(DSVM PRIVATE /MANIFEST:NO)
endif()
if(MINGW)
    target_link_options(DSVM PRIVATE -municode -static)
    target_link_options(DSVM-CLI PRIVATE -municode -static)
endif()
add_custom_command(TARGET DSVM POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${PROJECT_SOURCE_DIR}/locales" "$<TARGET_FILE_DIR:DSVM>/locales"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:DSVM>/config"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/config/classification.rules"
    "$<TARGET_FILE_DIR:DSVM>/config/classification.rules"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/config/cleanup.rules"
    "$<TARGET_FILE_DIR:DSVM>/config/cleanup.rules")
if(MSVC)
    target_link_options(DSVM PRIVATE /PDBALTPATH:%_PDB%)
    target_link_options(DSVM-CLI PRIVATE /PDBALTPATH:%_PDB%)
endif()
add_library(dsvm_semantic STATIC
    src/semantic/asar.c src/semantic/dkl/dkl.c src/semantic/catalog_adapter.c src/semantic/layout_observations.c src/semantic/layout_products.c src/semantic/layout_profiles.c src/semantic/families.c src/semantic/model_headers.c src/semantic/install_proof.c src/semantic/relationships.c src/semantic/development_files.c src/semantic/staging.c src/semantic/public_index.c src/semantic/role_text.c
    src/semantic/engine.c src/semantic/knowledge.c src/semantic/reader.c
    src/semantic/manifests.c src/semantic/formats.c src/semantic/streams.c src/semantic/unity.c src/semantic/audio.c src/semantic/roles.c src/semantic/deps.c src/semantic/layout.c src/semantic/pe.c
    src/semantic/textsig.c src/semantic/tensor.c src/semantic/labels.c src/semantic/validator.c
    src/semantic/levels.c src/semantic/descriptions.c src/semantic/ownership.c src/semantic/steam.c
    src/semantic/platforms.c src/semantic/registry.c src/semantic/containers.c
    src/semantic/common.c src/semantic/observations.c src/semantic/pack_headers.c src/semantic/code_headers.c src/semantic/history.c src/semantic/uv.c src/semantic/focus.c
    src/semantic/context.c src/semantic/so.c src/semantic/reason.c)
target_include_directories(dsvm_semantic PUBLIC include PRIVATE src/core src/semantic)
target_link_libraries(dsvm_semantic PUBLIC dsvm_core PRIVATE dsvm_sqlite advapi32 shlwapi)
target_sources(DSVM-CLI PRIVATE src/cli/semantic.c)
target_compile_definitions(DSVM-CLI PRIVATE DSVM_SEMANTIC_CLI)
target_link_libraries(DSVM-CLI PRIVATE dsvm_semantic)
target_link_libraries(dsvm_gui PUBLIC dsvm_semantic)
foreach(app DSVM DSVM-CLI)
    add_custom_command(TARGET ${app} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${app}>/packs/knowledge"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/packs/knowledge/semantics.sqlite"
                "$<TARGET_FILE_DIR:${app}>/packs/knowledge/semantics.sqlite"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/packs/knowledge/public.sqlite"
                "$<TARGET_FILE_DIR:${app}>/packs/knowledge/public.sqlite"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/packs/knowledge/layout.dkl"
                "$<TARGET_FILE_DIR:${app}>/packs/knowledge/layout.dkl")
endforeach()
install(DIRECTORY packs/knowledge DESTINATION packs COMPONENT Knowledge)

target_compile_definitions(dsvm_semantic PRIVATE SEM_PHASE=6)
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
install(FILES third_party/sqlite/NOTICE.txt DESTINATION third_party/sqlite)
install(FILES config/classification.rules config/cleanup.rules DESTINATION config)
install(DIRECTORY locales DESTINATION .)
install(TARGETS DSVM DSVM-CLI RUNTIME DESTINATION .)
install(FILES README.md README_zh-CN.md DEEP.md LICENSE NOTICE.txt THIRD_PARTY_NOTICES.md USAGE.md USAGE_zh-CN.md DESTINATION .)
foreach(app DSVM DSVM-CLI)
    add_custom_command(TARGET ${app} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/packs/so"
        "$<TARGET_FILE_DIR:${app}>/packs/so")
endforeach()
install(DIRECTORY packs/so DESTINATION packs COMPONENT SO)
add_executable(DSVM-Reason src/reason/worker.c src/reason/worker.rc)
set_property(SOURCE src/reason/worker.rc APPEND PROPERTY OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/src/gui/version.rc;${PROJECT_SOURCE_DIR}/src/reason/worker.manifest")
target_include_directories(DSVM-Reason PRIVATE src/core)
target_include_directories(DSVM-Reason SYSTEM PRIVATE third_party/llama)
target_link_libraries(DSVM-Reason PRIVATE dsvm_core)
if(MSVC)
    target_link_options(DSVM-Reason PRIVATE /MANIFEST:NO /PDBALTPATH:%_PDB%)
endif()
if(MINGW)
    target_link_options(DSVM-Reason PRIVATE -municode -static)
endif()
install(TARGETS DSVM-Reason RUNTIME DESTINATION . COMPONENT Reason)
add_custom_target(reason_fingerprint
    COMMAND ${CMAKE_COMMAND} "-DWORKER=$<TARGET_FILE:DSVM-Reason>"
        "-DDEST=${CMAKE_CURRENT_BINARY_DIR}/reason/$<CONFIG>"
        -P "${PROJECT_SOURCE_DIR}/tools/semantic/worker_hash.cmake" VERBATIM)
add_dependencies(reason_fingerprint DSVM-Reason)
add_dependencies(dsvm_semantic reason_fingerprint)
target_include_directories(dsvm_semantic PRIVATE src/reason "${CMAKE_CURRENT_BINARY_DIR}/reason/$<CONFIG>")
target_link_libraries(dsvm_semantic PRIVATE psapi)
if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_executable(b3_catalog semtests/b3_catalog.c)
    target_include_directories(b3_catalog PRIVATE src/semantic src/core)
    target_link_libraries(b3_catalog PRIVATE dsvm_semantic dsvm_sqlite)
    if(MINGW)
        target_link_options(b3_catalog PRIVATE -static)
    endif()
    add_test(NAME semantic.b3_catalog COMMAND b3_catalog)
    add_executable(b3_registration semtests/b3_registration.c)
    target_include_directories(b3_registration PRIVATE src/semantic src/core)
    target_link_libraries(b3_registration PRIVATE dsvm_semantic dsvm_sqlite)
    if(MINGW)
        target_link_options(b3_registration PRIVATE -static)
    endif()
    add_test(NAME semantic.b3_registration COMMAND b3_registration)
    add_executable(b3_profiles semtests/b3_profiles.c)
    target_include_directories(b3_profiles PRIVATE src/semantic src/core)
    target_link_libraries(b3_profiles PRIVATE dsvm_semantic dsvm_sqlite)
    if(MINGW)
        target_link_options(b3_profiles PRIVATE -static)
    endif()
    add_dependencies(b3_profiles DSVM-CLI)
    add_test(NAME semantic.b3_profiles COMMAND b3_profiles)
    add_executable(scope_fixture semtests/b3_fixture.c semtests/b3_fixture.rc)
    set_target_properties(scope_fixture PROPERTIES OUTPUT_NAME Meadow)
    # Only inert locally built executables. Tests read resources and never launch them.
    function(dsvm_layout_sample target PUBLIC_FILE PUBLIC_PRODUCT)
        set(PUBLIC_VER "2,1")
        set(PUBLIC_TEXT "2.1")
        set(PUBLIC_KIND VFT_APP)
        if(target MATCHES "^scope_py")
            set(PUBLIC_VER "3,13")
            set(PUBLIC_TEXT "3.13")
        elseif(target STREQUAL "scope_word" OR target STREQUAL "scope_excel")
            set(PUBLIC_VER "16,0")
            set(PUBLIC_TEXT "16.0")
        endif()
        if(target STREQUAL "scope_pylib")
            set(PUBLIC_KIND VFT_DLL)
        endif()
        configure_file(semtests/b3_layout.rc.in "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc" @ONLY)
        if(target STREQUAL "scope_pylib")
            add_library(${target} SHARED semtests/b3_module.c "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
            set_target_properties(${target} PROPERTIES PREFIX "")
        else()
            add_executable(${target} semtests/b3_fixture.c "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
        endif()
    endfunction()
    dsvm_layout_sample(scope_pylib python313.dll "Python")
    dsvm_layout_sample(scope_node node.exe "Node.js")
    dsvm_layout_sample(scope_edge msedge.exe "Microsoft Edge")
    dsvm_layout_sample(scope_chrome chrome.exe "Google Chrome")
    dsvm_layout_sample(scope_firefox firefox.exe "Mozilla Firefox")
    dsvm_layout_sample(scope_obs obs64.exe "OBS Studio")
    dsvm_layout_sample(scope_blender blender.exe "Blender")
    dsvm_layout_sample(scope_devcpp devcpp.exe "Dev-C++")
    dsvm_layout_sample(scope_code Code.exe "Visual Studio Code")
    dsvm_layout_sample(scope_ae AfterFX.exe "Adobe After Effects")
    dsvm_layout_sample(scope_chrome_proxy chrome_proxy.exe "Google Chrome")
    dsvm_layout_sample(scope_edge_proxy msedge_proxy.exe "Microsoft Edge")
    dsvm_layout_sample(scope_blender_launcher blender-launcher.exe "Blender")
    dsvm_layout_sample(scope_steam Steam.exe "Steam")
    dsvm_layout_sample(scope_excel EXCEL.EXE "Microsoft Excel")
    dsvm_layout_sample(scope_word WINWORD.EXE "Microsoft Word")
    dsvm_layout_sample(scope_py python.exe "Python")
    dsvm_layout_sample(scope_pyw pythonw.exe "Python")
    dsvm_layout_sample(scope_vm vmware.exe "VMware Workstation")
    dsvm_layout_sample(scope_player vmplayer.exe "VMware Workstation Player")
    dsvm_layout_sample(scope_vm_mgr vmware-vdiskmanager.exe "VMware Workstation")
    dsvm_layout_sample(scope_electron electron.exe "Electron")
    dsvm_layout_sample(scope_pytool tool.exe "Python 3.13")
    dsvm_layout_sample(scope_red Cyberpunk2077.exe "Cyberpunk 2077")
    dsvm_layout_sample(scope_redtool redMod.exe "REDmod")
    add_library(semantic_fixture SHARED semtests/b3_module.c)
    set_target_properties(semantic_fixture PROPERTIES PREFIX "")
    add_test(NAME semantic.b3_roots COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_roots.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures" "$<TARGET_FILE:semantic_fixture>" "$<TARGET_FILE:scope_fixture>")
    set_tests_properties(semantic.b3_roots PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_layout COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_layout.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_layout PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_icu COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_icu.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_icu PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_consistency COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_consistency.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_consistency PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_portable_layout COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_portable_layout.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_portable_layout PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_declaration_edges COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_declaration_edges.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_declaration_edges PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_desktop COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_desktop.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_desktop PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_apps COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_apps.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_apps PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_vendor COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_vendor.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_vendor PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_proofs COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_proofs.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures" "$<TARGET_FILE:semantic_fixture>" "$<TARGET_FILE:scope_fixture>")
    set_tests_properties(semantic.b3_proofs PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_scope_conflict COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_scope_conflict.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures" "$<TARGET_FILE:semantic_fixture>" "$<TARGET_FILE:scope_fixture>")
    set_tests_properties(semantic.b3_scope_conflict PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_sources COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_sources.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_sources PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_headers COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_headers.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_headers PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_gguf COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_gguf.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_gguf PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_public COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_public.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b3_public PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.b3_engine COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/b3_engine.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures" "$<TARGET_FILE:semantic_fixture>" "$<TARGET_FILE:scope_fixture>")
    set_tests_properties(semantic.b3_engine PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME semantic.contract COMMAND "${Python3_EXECUTABLE}" -IB
        "${PROJECT_SOURCE_DIR}/semtests/contracts.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    add_test(NAME semantic.negative COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/negative.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    add_executable(semantic_native semtests/native.c)
    target_link_libraries(semantic_native PRIVATE dsvm_semantic)
    if(MINGW)
        target_link_options(semantic_native PRIVATE -municode -static)
    endif()
    add_test(NAME semantic.native COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/native.py" "$<TARGET_FILE:semantic_native>"
        "$<TARGET_FILE_DIR:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    add_test(NAME semantic.predict COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/predict.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    add_executable(semantic_profile EXCLUDE_FROM_ALL semtests/gameprobe.c)
    target_link_libraries(semantic_profile PRIVATE dsvm_semantic dsvm_sqlite)
    target_include_directories(semantic_profile PRIVATE src/semantic src/core)
    if(MINGW)
        target_link_options(semantic_profile PRIVATE -municode -static)
    endif()
    add_test(NAME semantic.unity_stream COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/unity_stream.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.unity_stream PROPERTIES TIMEOUT 180)
    add_test(NAME semantic.preamble COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/preamble.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.preamble PROPERTIES TIMEOUT 180)
    add_test(NAME semantic.deps COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/deps.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.deps PROPERTIES TIMEOUT 180)
    add_test(NAME semantic.game COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/game.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    add_executable(semantic_cancel semtests/cancel_reason.c)
    target_link_libraries(semantic_cancel PRIVATE dsvm_semantic)
    if(MINGW)
        target_link_options(semantic_cancel PRIVATE -municode -static)
    endif()
    add_test(NAME semantic.deep COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/deep.py" "$<TARGET_FILE:DSVM-CLI>" "$<TARGET_FILE:DSVM-Reason>"
        "$<TARGET_FILE:semantic_cancel>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.deep semantic.game semantic.predict PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_executable(semantic_math semtests/math.c)
    target_link_libraries(semantic_math PRIVATE dsvm_semantic dsvm_sqlite)
    target_include_directories(semantic_math PRIVATE src/semantic src/core)
    if(MINGW)
        target_link_options(semantic_math PRIVATE -municode -static)
    endif()
    set(DSVM_MATH_REFERENCE "" CACHE FILEPATH "Optional external numerical reference test driver")
    if(DSVM_MATH_REFERENCE)
        add_test(NAME semantic.math COMMAND "${Python3_EXECUTABLE}" -IB
            "${DSVM_MATH_REFERENCE}" "$<TARGET_FILE:semantic_math>"
            "$<TARGET_FILE_DIR:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
        set_tests_properties(semantic.math PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    endif()
    add_executable(semantic_replay EXCLUDE_FROM_ALL semtests/replay.c)
    target_link_libraries(semantic_replay PRIVATE dsvm_semantic psapi)
    if(MINGW)
        target_link_options(semantic_replay PRIVATE -municode -static)
    endif()
    add_test(NAME semantic.layouts COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/layouts.py"
        "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.layouts PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_library(semantic_module SHARED semtests/module.c)
    add_test(NAME semantic.b2_layers COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/b2_layers.py"
        "$<TARGET_FILE:DSVM-CLI>" "$<TARGET_FILE:semantic_module>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.b2_layers PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME semantic.pack_layers COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/pack_layers.py"
        "$<TARGET_FILE:DSVM-CLI>" "$<TARGET_FILE:semantic_module>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.pack_layers PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME semantic.scope COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/scope.py"
        "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.scope PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.roles COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/roles.py"
        "$<TARGET_FILE:DSVM-CLI>" "$<TARGET_FILE:semantic_module>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.roles PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.audio COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/audio.py"
        "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.audio PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.library COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/library.py"
        "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.library PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.zip64 COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/zip64.py"
        "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.zip64 PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.streams COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/streams.py"
        "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.streams PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.text COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/text.py"
        "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.text PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.peer COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/peer.py"
        "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.peer PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.paired COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/paired.py"
        "$<TARGET_FILE:DSVM-CLI>" "$<TARGET_FILE:semantic_math>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.paired PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME semantic.context COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/semtests/context.py" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.context semantic.native semantic.contract semantic.negative PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
endif()
if(BUILD_TESTING)
    add_executable(semantic_ui semtests/ui.c src/gui/app.rc)
    target_include_directories(semantic_ui PRIVATE src/gui src/core)
    target_link_libraries(semantic_ui PRIVATE dsvm_gui psapi windowscodecs)
    if(MSVC)
        target_link_options(semantic_ui PRIVATE /MANIFEST:NO)
    else()
        target_link_options(semantic_ui PRIVATE -municode -static)
    endif()
    add_test(NAME semantic.ui COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/ui.py"
        "$<TARGET_FILE:semantic_ui>" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures")
    set_tests_properties(semantic.ui PROPERTIES TIMEOUT 270 RUN_SERIAL TRUE)
    add_executable(rc_flow semtests/rc_flow.c src/gui/app.rc)
    target_include_directories(rc_flow PRIVATE src/gui src/core)
    target_link_libraries(rc_flow PRIVATE dsvm_gui psapi windowscodecs)
    add_dependencies(rc_flow DSVM DSVM-CLI)
    if(MSVC)
        target_link_options(rc_flow PRIVATE /MANIFEST:NO)
    else()
        target_link_options(rc_flow PRIVATE -municode -static)
    endif()
    add_executable(rc2_policy semtests/acceleration_test.c)
    target_include_directories(rc2_policy PRIVATE src/core)
    target_include_directories(rc2_policy SYSTEM PRIVATE third_party/llama)
    target_link_libraries(rc2_policy PRIVATE dsvm_core)
    if(MINGW)
        target_link_options(rc2_policy PRIVATE -static)
    endif()
    add_test(NAME rc2.acceleration COMMAND rc2_policy)
    add_executable(rc2_native semtests/hub_test.c src/gui/app.rc)
    target_include_directories(rc2_native PRIVATE src/gui src/core)
    target_link_libraries(rc2_native PRIVATE dsvm_gui psapi windowscodecs)
    add_dependencies(rc2_native DSVM DSVM-CLI)
    if(MSVC)
        target_link_options(rc2_native PRIVATE /MANIFEST:NO)
    else()
        target_link_options(rc2_native PRIVATE -municode -static)
    endif()
    foreach(case IN ITEMS hardware drives groups layout media cards explore stability)
        add_test(NAME rc2.${case} COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/rc_cases.py"
            "$<TARGET_FILE:rc2_native>" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/hub-fixtures" "hub_${case}")
        set_tests_properties(rc2.${case} PROPERTIES TIMEOUT 160 RUN_SERIAL TRUE)
    endforeach()
    foreach(which IN ITEMS flow totals degraded)
        add_test(NAME rc.${which} COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/semtests/rc_cases.py"
            "$<TARGET_FILE:rc_flow>" "$<TARGET_FILE:DSVM-CLI>" "${CMAKE_BINARY_DIR}/sem-fixtures" "${which}")
        set_tests_properties(rc.${which} PROPERTIES TIMEOUT 220 RUN_SERIAL TRUE)
    endforeach()
endif()
