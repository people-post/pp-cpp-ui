# Module library: ui_base
ui_add_module(base)

# Auto-maintained sources for ui_base.
target_sources(ui_base PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/DataExpressionTools.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Clock.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Clock.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/ControlledLifetimeResource.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/FileInterface.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/GraphemeBreak.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/GraphemeBreak.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/IdNameMap.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/Log.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/LogDefault.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/LogDefault.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/Math.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Memory.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Memory.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/ObserverPtr.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Pool.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/Pool.inl"
	"${CMAKE_CURRENT_SOURCE_DIR}/Profiling.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Stream.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/StreamFile.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/StreamFile.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/StreamMemory.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/StringUtilities.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/SystemInterface.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/TextInputHandler.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/TextInputMethodEditor.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Traits.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Tween.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/TypeConverter.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/URL.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/Variant.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/precompiled.h"
)

if(PP_UI_BUILD_TESTS OR UI_TESTS)
	add_subdirectory(tests)
endif()
