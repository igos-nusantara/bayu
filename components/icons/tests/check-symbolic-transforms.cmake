# Fails if a Bayu symbolic icon puts a transform on a <g> element.
#   cmake -DICON_SOURCE_DIR=<components/icons/src> -P check-symbolic-transforms.cmake
#
# GTK 4.22's symbolic icon loader misplaces the children of a transformed group
# (GitHub #155: the close glyph is drawn off-centre in libadwaita titlebar
# buttons). Transforms on path, rect, circle and the other shapes are fine, so
# keep a group's transform on its children instead ("G C", outer first).
if(NOT ICON_SOURCE_DIR)
  message(FATAL_ERROR "ICON_SOURCE_DIR is not set")
endif()

file(GLOB_RECURSE _icons LIST_DIRECTORIES false
  "${ICON_SOURCE_DIR}/*-symbolic.svg")
list(LENGTH _icons _count)
if(_count EQUAL 0)
  message(FATAL_ERROR "no symbolic icons found under ${ICON_SOURCE_DIR}")
endif()

set(_bad "")
foreach(_icon IN LISTS _icons)
  file(READ "${_icon}" _svg)
  string(REGEX REPLACE "[\r\n\t]" " " _svg "${_svg}")
  if(_svg MATCHES "<(svg:)?g( [^>]*)? transform *=")
    file(RELATIVE_PATH _rel "${ICON_SOURCE_DIR}" "${_icon}")
    string(APPEND _bad "\n  ${_rel}")
  endif()
endforeach()

if(_bad)
  message(FATAL_ERROR
    "symbolic icons with a transform on <g> (GTK 4.22 draws their children "
    "in the wrong place; move the transform onto the children):${_bad}")
endif()
message(STATUS "${_count} symbolic icons, none with a transform on <g>")
