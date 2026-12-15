# "board" component: just the pin map header (include/board_pins.h).
# It has no .c files, so SRCS is empty. INCLUDE_DIRS tells the compiler where
# other components can find board_pins.h.
idf_component_register(INCLUDE_DIRS "include")
