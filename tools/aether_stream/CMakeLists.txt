cmake_minimum_required(VERSION 3.16)
project(aether_python_stream VERSION 0.1.0 LANGUAGES NONE)
install(FILES __init__.py __main__.py stream.py
    DESTINATION share/aether-stream/python/aether_stream)
install(PROGRAMS aether-stream.py DESTINATION bin)
install(FILES README.md DESTINATION share/doc/aether-stream)
install(FILES ../../LICENSE DESTINATION share/aether-stream)
