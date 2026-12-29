#pragma once

#include <NetImmerse/NiObjectNET.h>

struct BSFixedString;

struct NiAVObject : NiObjectNET
{
    virtual ~NiAVObject();

    virtual void sub_26();
    virtual void sub_27();
    virtual void sub_28();
    virtual void sub_29();
    virtual NiAVObject* GetByName(BSFixedString& aName);

    uint8_t pad30[0xA0 - 0x30];
    NiPoint3 worldTranslate; // SE and AE: world transform at 7C, its rotation takes 24 bytes
    uint8_t padAC[0x110 - 0xAC];
};

static_assert(sizeof(NiAVObject) == 0x110);
static_assert(offsetof(NiAVObject, worldTranslate) == 0xA0);
