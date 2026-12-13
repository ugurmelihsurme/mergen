# B-061 consumer fixture (REQ-DEPLOY-01): the smallest possible downstream
# project. Configured ONLY by tests/run_install_consumer_test.sh against an
# installed deploy prefix — it must never be part of the main build.
cmake_minimum_required(VERSION 3.17)
project(mo_maldds_consumer C)

# The exact line DEPLOY.md promises consumers: config from the installed
# package, link the namespaced target.
find_package(moMalDDS REQUIRED)

add_executable(consumer main.c)
target_link_libraries(consumer PRIVATE moMalDDS::momaldds)