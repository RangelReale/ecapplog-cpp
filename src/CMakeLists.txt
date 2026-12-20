set(INCLUDE_DIR ${PROJECT_SOURCE_DIR}/include)

add_library(ecapplogcpp-objs OBJECT
	${INCLUDE_DIR}/ecapplogcpp/Client.h
	Client.cpp
	${INCLUDE_DIR}/ecapplogcpp/Data.h
	Data.cpp
	Cmd.h
	Cmd.cpp
	SafeQueue.h
	platform/Socket.h
)

# Code that only some platforms compile has files of its own, so that CI can tell which
# platforms a change affects (the platforms list in .github/workflows/ci.yml).
if(WIN32)
	target_sources(ecapplogcpp-objs PRIVATE platform/Socket_windows.cpp)
else()
	target_sources(ecapplogcpp-objs PRIVATE platform/Socket_posix.cpp)
endif()

target_compile_features(ecapplogcpp-objs PUBLIC cxx_std_17)

# This is only necessary for older compilers, but doesn't hurt
set_target_properties(ecapplogcpp-objs PROPERTIES POSITION_INDEPENDENT_CODE 1)
