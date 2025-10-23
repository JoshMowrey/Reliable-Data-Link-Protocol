add_executable(rdt_sim_test simulation_test.c)

# Link the RDT library and pthread
target_link_libraries(rdt_sim_test PRIVATE rdt_lib pthread)