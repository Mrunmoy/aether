"""
Shared scalar vocabulary for the IDL parsers.

Portable emitters own their explicit wire representations; service IDs are
assigned by the application, never derived from names.
"""

# IDL type name → C++ type name.
TYPE_MAP = {
    "uint8":   "uint8_t",
    "uint16":  "uint16_t",
    "uint32":  "uint32_t",
    "uint64":  "uint64_t",
    "int8":    "int8_t",
    "int16":   "int16_t",
    "int32":   "int32_t",
    "int64":   "int64_t",
    "float32": "float",
    "float64": "double",
    "bool":    "bool",
    "string":  "char",
}
