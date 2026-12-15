#include "../Source/RCRacingPractice/B74Settlement.h"
#include <cassert>
#include <iostream>

int main()
{
    using namespace B74;
    Setup setup;
    for (const auto& product:TireCatalog)
    {
        const TireAssembly assembly{product.tread};
        assert(assembly.Fits(product.front) && !assembly.Fits(!product.front));
    }
    Reading stock;
    assert(Settle(setup,stock));
    for (auto& axle:setup.tires)
        assert(axle.Response().grip==1 && axle.Response().cornering==1);
    auto& front=setup.tires[0];
    auto& rear=setup.tires[1];
    front.glued=true;
    assert(front.Response().cornering<1 && rear.Response().cornering==1);
    front.tread=Tread::FuzzFront;
    rear.tread=Tread::FuzzRear;
    assert(rear.Response().grip<1 && rear.Response().cornering<1);
    assert(front.Response().grip==1);
    Reading current;
    assert(Settle(setup,current));
    for (int i=0;i<4;++i) assert(stock.height[i]==current.height[i]);
    rear.tread=Tread::MiniDart;
    auto mini=rear.Response();
    assert(mini.grip==1 && mini.cornering!=1);
    rear.insert=TirePart::ClosedCell;
    assert(rear.Response().cornering>mini.cornering);
    rear.wheel=TirePart::Flex;
    rear.insert=TirePart::Tubby;
    assert(rear.Response().cornering<mini.cornering);
    rear.wheel=TirePart::Mono3353;
    assert(!Settle(setup,current));
    rear.wheel=TirePart::Schumacher;
    assert(Settle(setup,current));
    rear.firm=true;
    auto firm=rear.Response();
    assert(firm.grip<mini.grip);
    rear.scrubbed=true;
    assert(rear.Response().grip<firm.grip);
    rear.tread=Tread::PinSwag;
    assert(!Settle(setup,current));
    rear.tread=Tread::Mezzo;
    front.tread=Tread::FuzzRear;
    assert(!Settle(setup,current));
    std::cout<<"B74 tire assembly bench passed\n";
}
