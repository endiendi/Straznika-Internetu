#ifndef EVENT_LOG_H
#define EVENT_LOG_H

#include <LittleFS.h>

static const size_t EVENT_LOG_MAX_BYTES = 16384;
static const size_t EVENT_LOG_KEEP_BYTES = 8192;

inline bool appendEventLog(const char *path, const char *temporaryPath, const String &line)
{
    if (LittleFS.exists(temporaryPath) && !LittleFS.remove(temporaryPath))
        return false;
    File input = LittleFS.open(path, "r");
    if (!input && LittleFS.exists(path))
        return false;
    size_t size = input ? input.size() : 0;
    if (size + line.length() > EVENT_LOG_MAX_BYTES && input)
    {
        size_t offset = size > EVENT_LOG_KEEP_BYTES ? size - EVENT_LOG_KEEP_BYTES : 0;
        if (!input.seek(offset, SeekSet))
            return false;
        if (offset > 0)
        {
            while (input.available() && input.read() != '\n')
                yield();
        }
        File output = LittleFS.open(temporaryPath, "w");
        if (!output)
            return false;
        uint8_t buffer[256];
        bool ok = true;
        while (input.available())
        {
            size_t count = input.read(buffer, sizeof(buffer));
            if (count == 0 || output.write(buffer, count) != count)
            {
                ok = false;
                break;
            }
            yield();
        }
        input.close();
        output.flush();
        ok = ok && !output.getWriteError();
        output.close();
        if (!ok || !LittleFS.rename(temporaryPath, path))
        {
            LittleFS.remove(temporaryPath);
            return false;
        }
    }
    else if (input)
        input.close();

    File output = LittleFS.open(path, "a");
    if (!output)
        return false;
    bool ok = output.print(line) == line.length();
    output.flush();
    ok = ok && !output.getWriteError();
    output.close();
    return ok;
}

#endif
