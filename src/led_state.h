#ifndef LED_STATE_H
#define LED_STATE_H

inline const char *ledColorForState(bool red, bool green, bool blue, int brightness)
{
    if (brightness <= 0 || (!red && !green && !blue))
        return "off";
    if (static_cast<int>(red) + static_cast<int>(green) + static_cast<int>(blue) > 1)
        return "mixed";
    return red ? "red" : green ? "green" : "blue";
}

#endif
