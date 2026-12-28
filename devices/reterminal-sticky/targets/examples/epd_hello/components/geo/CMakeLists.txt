idf_component_register(
    # The camera API uses GeoPoint. The preset library is only built in host tests.
    SRCS "GeoPoint.cpp"
    INCLUDE_DIRS "."
)
