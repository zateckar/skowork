# Skowork.exe: wiring and resources.

# VERSIONINFO takes four numbers: the numeric part of the version (a pre-release suffix is dropped), then 0.
string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" _vnum "${SKOWORK_VERSION}")
if(NOT _vnum)
  message(FATAL_ERROR "SKOWORK_VERSION must start with MAJOR.MINOR.PATCH, got '${SKOWORK_VERSION}'")
endif()
string(REPLACE "." "," SKOWORK_VERSION_COMMAS "${_vnum}")
configure_file(build_info.h.in ${CMAKE_CURRENT_BINARY_DIR}/gen/app/build_info.h @ONLY)
configure_file(app.rc.in ${CMAKE_CURRENT_BINARY_DIR}/app.rc @ONLY)
set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/app.rc PROPERTIES OBJECT_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/app.manifest;${CMAKE_CURRENT_SOURCE_DIR}/skowork.ico")

add_library(wb_app STATIC
  app.cpp agent_service.cpp skill_authoring.cpp skill_save_tool.cpp automations_rpc.cpp mail_rpc.cpp connectors_rpc.cpp knowledge_rpc.cpp mail_trust.cpp meeting_rpc.cpp apps_rpc.cpp messaging_rpc.cpp agenda_rpc.cpp agenda_intake.cpp triage_rpc.cpp eval_rpc.cpp
  modules/agenda_module.cpp
  modules/agent_module.cpp
  modules/apps_module.cpp
  modules/common.cpp
  modules/decision_log_module.cpp
  modules/desktop_modules.cpp
  modules/evaluation_module.cpp
  modules/host_module.cpp
  modules/identity_module.cpp
  modules/inbox_module.cpp
  modules/knowledge_module.cpp
  modules/mail_module.cpp
  modules/mcp_module.cpp
  modules/meetings_module.cpp
  modules/messaging_module.cpp
  modules/model_module.cpp
  modules/modules.cpp
  modules/policy_module.cpp
  modules/report_module.cpp
  modules/scheduler_module.cpp
  modules/skill_authoring_module.cpp
  modules/skills_module.cpp
  modules/storage_module.cpp
  modules/teams_module.cpp
  modules/telemetry_module.cpp
  modules/tools_module.cpp
  modules/triage_module.cpp
  modules/window_module.cpp
  modules/workers_module.cpp)
target_include_directories(wb_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(wb_app PUBLIC wb_eval wb_telemetry wb_shell wb_inbox wb_scheduler wb_agenda wb_triage wb_teams wb_report wb_meeting wb_knowledge wb_mail wb_browser wb_computer wb_apps wb_messaging wb_mcp wb_api_connectors wb_tools wb_policy wb_sandbox wb_runtime wb_model wb_host wb_channel wb_identity wb_storage wb_platform wb_base secur32 wtsapi32)
skowork_warnings(wb_app)
# The host wiring is not a hot path; keep the installed client and its required license notices within the footprint budget.
target_compile_options(wb_app PRIVATE $<$<CONFIG:Release>:-Os>)

add_executable(Skowork WIN32 main.cpp ${CMAKE_CURRENT_BINARY_DIR}/app.rc)
target_link_libraries(Skowork PRIVATE wb_app)
# Our manifest replaces MinGW's default one.
target_link_options(Skowork PRIVATE -municode -Wl,--no-insert-timestamp)
if(SKOWORK_MANIFEST_LINK_OPTION)
  target_link_options(Skowork PRIVATE "${SKOWORK_MANIFEST_LINK_OPTION}")
endif()
skowork_warnings(Skowork)
set_target_properties(Skowork PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set_target_properties(Skowork PROPERTIES OUTPUT_NAME Skowork)
add_dependencies(Skowork skowork-worker skowork-app-runtime)
