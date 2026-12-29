// Virtual calls, several and virtual bases, casts, pointers to members, and what is constructed and destroyed when.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <typeinfo>
#include <utility>

struct Shape {
    virtual ~Shape() { std::printf("~Shape "); }
    virtual double area() const = 0;
    virtual Shape* clone() const = 0;
    virtual const char* name() const { return "shape"; }
};
struct Named {
    long id;
    explicit Named(long id) : id(id) {}
    virtual ~Named() { std::printf("~Named%ld ", id); }
    virtual long tag(int k) const { return id * 100 + k; }
    virtual Named* self() { return this; }
};
struct Circle : Shape {
    float r;
    explicit Circle(float r) : r(r) {}
    double area() const override { return 3 * double(r) * r; }
    Circle* clone() const override { return new Circle(*this); }
    const char* name() const override { return "circle"; }
};
struct Box final : Shape, Named { // the second base needs calls that move `this`
    short w, h;
    Box(short w, short h) : Named(w * h), w(w), h(h) {}
    ~Box() override { std::printf("~Box "); }
    double area() const override { return w * h; }
    Box* clone() const override { return new Box(w, h); }
    long tag(int k) const override { return w * 1000 + h * 10 + k; }
    Box* self() override { return this; }
};

struct Root {
    int n;
    Root(int n) : n(n) { std::printf("Root%d ", n); }
    virtual ~Root() { std::printf("~Root%d ", n); }
    virtual int who() { return n; }
};
struct Left : virtual Root {
    long a[3] = {1, 2, 3};
    Left() : Root(1) { std::printf("Left%d ", who()); }
    ~Left() { std::printf("~Left%d ", who()); }
    int who() override { return 10 + n; }
};
struct Right : virtual Root {
    char c = 'r';
    Right() : Root(2) { std::printf("Right%d ", who()); }
    ~Right() { std::printf("~Right%d ", who()); }
    int who() override { return 20 + n + c; }
};
struct Both : Left, Right {
    double d = 0.5;
    Both() : Root(3) { std::printf("Both%d ", who()); }
    ~Both() { std::printf("~Both%d ", who()); }
    int who() override { return 30 + n + int(a[2]) + c; }
};

struct Pieces {
    int i = 7;
    double d = 2.5;
    signed char c = -3;
    int plus(int k) { return i + k; }
    virtual int times(int k) { return i * k; }
    int kept(int k) const noexcept { return i - k; }
};
struct More : Named, Pieces {
    More() : Named(5) {}
    int times(int k) override { return i * k + 1; }
};

struct Counted {
    static inline int alive = 0, made = 0;
    int n;
    Counted() : n(++made) { ++alive; }
    Counted(const Counted& o) : n(o.n * 10) { ++alive; }
    ~Counted() { --alive, std::printf("-%d ", n); }
    static void* operator new[](std::size_t size) { return std::printf("new "), std::malloc(size); }
    static void operator delete[](void* p) { std::printf("delete\n"), std::free(p); }
};
struct alignas(64) Wide { char c[70]; Wide() { c[0] = c[69] = 1; } ~Wide() { std::printf("wide%d ", c[0] + c[69]); } };

[[gnu::noinline]] long ask(Named& n, int k) { return n.tag(k); }
[[gnu::noinline]] int through(Pieces& p, int (Pieces::*f)(int), int k) { return (p.*f)(k); }
[[gnu::noinline]] int apart(Root* r) { return r->who(); }

int main() {
    std::unique_ptr<Shape> shapes[] = {std::make_unique<Circle>(2.f), std::make_unique<Box>(3, 4), std::unique_ptr<Shape>(new Box(5, 6))};
    for (auto& s : shapes) {
        std::unique_ptr<Shape> copy(s->clone());
        auto* named = dynamic_cast<Named*>(copy.get());
        std::printf("%s %g %d %ld ", copy->name(), copy->area(), typeid(*copy) == typeid(Box), named ? ask(*named, 7) : -1);
        if (named) std::printf("%d %d ", dynamic_cast<Shape*>(named) == copy.get(), dynamic_cast<Box*>(named->self())->w);
    }
    std::puts("");
    Named* second = new Box(7, 8);
    delete second;
    std::puts("");
    {
        Both both;
        Right& right = both;
        std::printf("| %d %d %d ", apart(&both), apart(&right), dynamic_cast<Left&>(right).who());
        std::printf("%d %d | ", dynamic_cast<Both*>(static_cast<Root*>(&both)) == &both, dynamic_cast<Named*>(static_cast<Root*>(&both)) == nullptr);
        Right alone;
        std::printf("%d | ", apart(&alone));
        try { (void)dynamic_cast<Left&>(static_cast<Root&>(alone)); } catch (const std::bad_cast&) { std::printf("bad cast | "); }
    }
    std::puts("");
    More more;
    int (Pieces::*f[])(int) = {&Pieces::plus, &Pieces::times};
    int (More::*g)(int) = &Pieces::times;
    double Pieces::*d = &Pieces::d;
    signed char More::*c = &More::c;
    int (Pieces::*k)(int) const noexcept = &Pieces::kept, (Pieces::*none)(int) = nullptr;
    std::printf("%d %d %d %g %d %d %d\n", through(more, f[0], 5), through(more, f[1], 5), (more.*g)(6), more.*d, more.*c, (more.*k)(4), none == nullptr);
    int n = 3;
    Counted* row = new Counted[std::size_t(n)];
    { Counted copies[2] = {row[1], row[2]}; std::printf("%d %d %d: ", copies[0].n, copies[1].n, Counted::alive); }
    delete[] row;
    Wide* wide = new Wide[2];
    std::printf("%d %d ", int(reinterpret_cast<unsigned long>(wide) % 64), int(sizeof(Wide)));
    delete[] wide;
    std::puts("");
}
