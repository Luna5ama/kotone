# clap-wrapper c3a2531 exposes the context menu extension but leaves popup()
# unimplemented. Compile a local copy with just that stub filled in. Never
# modify the SDK checkout, which can be shared with other plug-ins.
set(wrapper_target Kotone_vst3-clap-wrapper-vst3-lib)
set(wrapper_src "${CLAP_WRAPPER_CMAKE_CURRENT_SOURCE_DIR}/src")
set(wrapper_file "${wrapper_src}/wrapasvst3.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${wrapper_file}")
file(READ "${wrapper_file}" wrapper_code)
set(popup_stub [=[bool ClapAsVst3::context_menu_popup(const clap_context_menu_target_t *target, int32_t screen_index,
                                    int32_t x, int32_t y)
{
  return false;
}]=])
set(popup_impl [=[bool ClapAsVst3::context_menu_popup(const clap_context_menu_target_t *target, int32_t,
                                    int32_t x, int32_t y)
{
  if (!componentHandler3 || !_wrappedview || !target ||
      target->kind != CLAP_CONTEXT_MENU_TARGET_KIND_PARAM)
    return false;
  const Steinberg::Vst::ParamID id = target->id & 0x7FFFFFFF;
  auto menu = Steinberg::owned(componentHandler3->createContextMenu(_wrappedview, &id));
  return menu && menu->popup(x, y) == Steinberg::kResultOk;
}]=])
string(REPLACE "${popup_stub}" "${popup_impl}" patched_wrapper "${wrapper_code}")
if(patched_wrapper STREQUAL wrapper_code)
  message(FATAL_ERROR "Unexpected clap-wrapper popup implementation. Check the SDK revision in docs/build.md.")
endif()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/kotone_wrapper.cpp"
     CONTENT "${patched_wrapper}" @ONLY)
get_target_property(wrapper_sources ${wrapper_target} SOURCES)
list(REMOVE_ITEM wrapper_sources "${wrapper_file}")
set_property(TARGET ${wrapper_target} PROPERTY SOURCES "${wrapper_sources}")
target_include_directories(${wrapper_target} PRIVATE "${wrapper_src}")
target_sources(${wrapper_target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/kotone_wrapper.cpp")
