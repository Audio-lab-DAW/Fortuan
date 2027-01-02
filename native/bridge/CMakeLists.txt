# Fortuan Bridge, the plug-in for other DAWs. The CLAP needs nothing; the VST3 needs the VST 3 SDK (VST3_SDK_ROOT).
# Built with the app and carried inside it (app/CMakeLists.txt); Fortuan puts it where DAWs look (app/rest/daw_bridge.cpp).
project(fortuan_bridge VERSION 1.0.0 LANGUAGES CXX)
if(APPLE)
  enable_language(OBJCXX)
endif()

add_library(fortuan-bridge-clap MODULE clap.cpp)
target_include_directories(fortuan-bridge-clap PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/clap)
set_target_properties(fortuan-bridge-clap PROPERTIES PREFIX "" OUTPUT_NAME "Fortuan Bridge" SUFFIX ".clap" CXX_VISIBILITY_PRESET hidden
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bridge)
if(APPLE)   # on the Mac a plug-in is a folder
  set_target_properties(fortuan-bridge-clap PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION "clap"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.fortuan.bridge.clap" MACOSX_BUNDLE_BUNDLE_NAME "Fortuan Bridge")
else()
  target_link_libraries(fortuan-bridge-clap PRIVATE $<$<PLATFORM_ID:Linux>:rt>)
endif()

if(VST3_SDK_ROOT)
  set(public_sdk_SOURCE_DIR ${VST3_SDK_ROOT}/public.sdk)
  set(SMTG_CREATE_PLUGIN_LINK OFF)   # no link into the builder's own plug-in folder
  set(SMTG_RUN_VST_VALIDATOR OFF)
  smtg_add_vst3plugin(FortuanBridge vst3.cpp ${public_sdk_SOURCE_DIR}/source/vst/vstsinglecomponenteffect.cpp)
  target_link_libraries(FortuanBridge PRIVATE sdk $<$<PLATFORM_ID:Linux>:rt>)
  # vstsinglecomponenteffect.cpp compiles vsteditcontroller.cpp again and the sdk library has it too. The Windows linker
  # stops on that; keep the first copy (ours), which is what the Mac and Linux linkers do.
  if(WIN32)
    target_link_options(FortuanBridge PRIVATE /FORCE:MULTIPLE)
  endif()
  if(SMTG_MAC)
    smtg_target_set_bundle(FortuanBridge BUNDLE_IDENTIFIER "com.fortuan.bridge" COMPANY_NAME "Fortuan")
  endif()
endif()
add_custom_target(fortuan-bridge DEPENDS fortuan-bridge-clap $<TARGET_NAME_IF_EXISTS:FortuanBridge>)
