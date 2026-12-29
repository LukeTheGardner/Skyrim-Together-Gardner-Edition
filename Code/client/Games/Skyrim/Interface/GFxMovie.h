#pragma once

#include <Interface/IMenu.h>

// What a menu shows. The order of the functions is the one in CommonLibSSE (RE/G/GFxMovie.h), and its branches agree on it.
struct GFxMovie : GRefCountImpl
{
    virtual void sub_01() = 0;
    virtual void sub_02() = 0;
    virtual void sub_03() = 0;
    virtual void sub_04() = 0;
    virtual void sub_05() = 0;
    virtual void sub_06() = 0;
    virtual void sub_07() = 0;
    virtual void sub_08() = 0;
    virtual void sub_09() = 0;
    virtual bool IsAvailable(const char* acpPath) const = 0; // 0A
    virtual void sub_0B() = 0;
    virtual void sub_0C() = 0;
    virtual void sub_0D() = 0;
    virtual void sub_0E() = 0;
    virtual void sub_0F() = 0;
    virtual bool SetVariable(const char* acpPath, const GFxValue& acValue, uint32_t aType) = 0; // 10
    virtual bool GetVariable(GFxValue* apValue, const char* acpPath) const = 0;                  // 11
    virtual void sub_12() = 0;
    virtual void sub_13() = 0;
    virtual void sub_14() = 0;
    virtual void sub_15() = 0;
    virtual void sub_16() = 0;
    virtual bool Invoke(const char* acpMethod, GFxValue* apResult, const GFxValue* apArguments, uint32_t aCount) = 0; // 17
};
static_assert(sizeof(GFxMovie) == 0x10);
