#include <catch2/catch.hpp>
#include <Gardner/ClassParts.h>
#include <typeinfo>

#ifdef _MSC_VER
namespace
{
template <class T> class Listener
{
public:
    virtual ~Listener() = default;
    virtual int Hear(const T*) { return 1; }
};

struct Step
{
};
struct Hit
{
};
struct Never
{
};
struct Plain
{
    uint64_t Number{};
};

class Base
{
public:
    virtual ~Base() = default;
    uint32_t Number{};
};

class Machine : public Base, public Listener<Step>, public Plain, public Listener<Hit>
{
};

class Rare : public virtual Base
{
};

constexpr char kStep[] = ".?AV?$Listener@UStep@?A0x";

// The compiler gives everything in this file a number of its own, so ask it for the names.
template <class T> const char* NameOf()
{
    return typeid(T).raw_name();
}

template <class T, class Parent> uint32_t Distance(T& aObject)
{
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(static_cast<Parent*>(&aObject)) - reinterpret_cast<uintptr_t>(&aObject));
}
}

TEST_CASE("A parent is found by its name in the description of a class", "[gardner.class_parts]")
{
    Machine machine;
    REQUIRE(std::strncmp(NameOf<Listener<Step>>(), kStep, sizeof(kStep) - 1) == 0);
    REQUIRE(Gardner::PlaceOfParent(&machine, NameOf<Listener<Step>>()) == Distance<Machine, Listener<Step>>(machine));
    REQUIRE(Gardner::PlaceOfParent(&machine, NameOf<Listener<Hit>>()) == Distance<Machine, Listener<Hit>>(machine));
    REQUIRE(Distance<Machine, Listener<Hit>>(machine) > Distance<Machine, Listener<Step>>(machine));
    REQUIRE(Gardner::PlaceOfParent(&machine, NameOf<Base>()) == 0u);

    const auto place = Gardner::PlaceOfParent(&machine, NameOf<Listener<Hit>>());
    auto* pListener = reinterpret_cast<Listener<Hit>*>(reinterpret_cast<uint8_t*>(&machine) + *place);
    REQUIRE(pListener->Hear(nullptr) == 1);
}

TEST_CASE("A parent that is not there has no place", "[gardner.class_parts]")
{
    Machine machine;
    REQUIRE_FALSE(Gardner::PlaceOfParent(&machine, NameOf<Listener<Never>>()));
    REQUIRE_FALSE(Gardner::PlaceOfParent(&machine, ""));
    REQUIRE_FALSE(Gardner::PlaceOfParent(nullptr, NameOf<Base>()));

    // The place of a virtual parent differs from object to object, and a part of an object does not know the whole.
    Rare rare;
    REQUIRE_FALSE(Gardner::PlaceOfParent(&rare, NameOf<Base>()));
    REQUIRE_FALSE(Gardner::PlaceOfParent(static_cast<Listener<Hit>*>(&machine), NameOf<Listener<Hit>>()));

    // Something that never had a description, for example a table that a plugin has put in its place
    const void* pNothing = nullptr;
    REQUIRE_FALSE(Gardner::PlaceOfParent(&pNothing, NameOf<Base>()));
    const uintptr_t table[] = {0, 0, 0}, number[] = {12345, 0, 0};
    const void* pOwnTable = &table[1];
    REQUIRE_FALSE(Gardner::PlaceOfParent(&pOwnTable, NameOf<Base>()));
    pOwnTable = &number[1];
    REQUIRE_FALSE(Gardner::PlaceOfParent(&pOwnTable, NameOf<Base>()));
}
#endif
