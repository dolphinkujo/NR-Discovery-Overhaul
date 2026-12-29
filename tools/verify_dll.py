import pefile
import sys

dll_path = sys.argv[1]
pe = pefile.PE(dll_path)
print(f"DLL: {dll_path}")
print(f"Machine: {hex(pe.FILE_HEADER.Machine)} (0x8664=x64)")
print("Imported DLLs:")
for entry in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
    name = entry.dll.decode("ascii", errors="ignore")
    funcs = [imp.name.decode("ascii", errors="ignore") if imp.name else f"ord_{imp.ordinal}" for imp in entry.imports]
    print(f"  - {name} ({len(funcs)} imports)")
