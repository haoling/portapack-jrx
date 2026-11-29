# JRX: Japanese receiver UI.

set(JRX_CPPSRC
	jrx/jfont.cpp
	jrx/jrx_log.cpp
	jrx/jrx_bands.cpp
	jrx/ui_jrx_receiver.cpp
	jrx/ui_jrx_bugsweep.cpp
)

# All JRX sources (including headers) are scanned for the Japanese characters
# they use; those glyphs are built into the firmware.
file(GLOB JRX_JFONT_SCAN_SOURCES CONFIGURE_DEPENDS
	${CMAKE_CURRENT_LIST_DIR}/*.cpp
	${CMAKE_CURRENT_LIST_DIR}/*.hpp
)

set(JRX_FONT_TOOL ${CMAKE_CURRENT_LIST_DIR}/../../tools/jrx/make_jfont.py)
set(JRX_FONT_BDF ${CMAKE_CURRENT_LIST_DIR}/../../tools/jrx/fonts/shnmk12.bdf)
set(JRX_SDCARD_DIR ${CMAKE_BINARY_DIR}/jrx_sdcard)

add_custom_command(
	OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/jrx_jfont_builtin.cpp ${JRX_SDCARD_DIR}/FONTS/JFONT12.BIN
	COMMAND ${CMAKE_COMMAND} -E make_directory ${JRX_SDCARD_DIR}/FONTS
	COMMAND python3 ${JRX_FONT_TOOL} ${JRX_FONT_BDF}
		${CMAKE_CURRENT_BINARY_DIR}/jrx_jfont_builtin.cpp
		${JRX_SDCARD_DIR}/FONTS/JFONT12.BIN
		${JRX_JFONT_SCAN_SOURCES}
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_LIST_DIR}/../../tools/jrx/sdcard ${JRX_SDCARD_DIR}
	DEPENDS ${JRX_FONT_TOOL} ${JRX_FONT_BDF} ${JRX_JFONT_SCAN_SOURCES}
	VERBATIM
)
