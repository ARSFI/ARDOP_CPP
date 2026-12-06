# ardop_host - host command interpreter and TCP host interface
# (upstream: HostInterfaceNoIPWorks.vb, "ARDOP TNC Interface Specification").
# This is the common interface for Winlink Express, Pat and MacWinlink.
# No sources yet (M4).

add_library(ardop_host INTERFACE)
add_library(ardop::host ALIAS ardop_host)
target_link_libraries(ardop_host INTERFACE ardop::protocol)
