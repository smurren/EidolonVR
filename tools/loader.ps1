$ErrorActionPreference='Stop'
# Rebuild the Win32 loader directly from pinned generated SDK sources.
$src=$sdk
$options=$cpp+@('-std=c++17','-DXR_OS_WINDOWS','-DNDEBUG','-DXR_USE_PLATFORM_WIN32','-DXR_USE_GRAPHICS_API_D3D12','-DXR_USE_GRAPHICS_API_D3D11','-DNOMINMAX',"-I$src/include","-I$src/src","-I$src/src/common","-I$src/src/loader","-I$src/src/external/jsoncpp/include")
$sources=@('api_layer_interface','loader_core','loader_init_data','loader_instance','loader_logger','loader_logger_recorders','loader_properties','manifest_file','runtime_interface','xr_generated_loader')|ForEach-Object {"$src/src/loader/$_.cpp"}
$sources+=@("$src/src/common/filesystem_utils.cpp","$src/src/common/object_info.cpp")
$sources+=@('reader','value','writer')|ForEach-Object {"$src/src/external/jsoncpp/src/lib_json/json_$_.cpp"}
& "$bin/i686-w64-mingw32-clang.exe" --no-default-config "-I$src/include" "-I$src/src/common" -O2 -c "$src/src/xr_generated_dispatch_table_core.c" -o dispatch.o
if($LASTEXITCODE){throw 'C dispatch build failed'}
& $compiler @options -shared @sources dispatch.o "-Wl,--kill-at,--no-insert-timestamp" "$src/src/loader/openxr-loader.def" -ladvapi32 -lshell32 -lole32 -lshlwapi -o "$mod/openxr_loader.dll"
if($LASTEXITCODE){throw 'Loader build failed'}
