# src/log_windows.c finishes every write to the log. Link it with these options.
set(MAXSPIN_LOG_WRAPS)
foreach(symbol fprintf vfprintf __mingw_fprintf __mingw_vfprintf fwrite fputs fputc)
    list(APPEND MAXSPIN_LOG_WRAPS "-Wl,--wrap=${symbol}")
endforeach()
