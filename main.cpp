#include <meta>
#include <vector>
#include <array>
#include <utility>
#include <iostream>
#include <ranges>


consteval auto GetMethods(std::meta::info type) {
    using namespace std::meta;
    return members_of(type, access_context::current()) | std::views::filter([] (info Info) { return !is_special_member_function(Info); }) | std::ranges::to<std::vector<info>>();
}

template<typename FuncT>
using VmethodT = decltype([] <typename RetT, typename... ArgsTs> (std::type_identity<RetT(ArgsTs...)>) {
    return std::type_identity<RetT(*)(void*, ArgsTs...)>{};
} (std::type_identity<FuncT>{}))::type;


consteval auto GetMethodWithName(std::meta::info type, std::string_view name) {
    auto methods = GetMethods(type);
    return *std::ranges::find_if(methods, [name] (std::meta::info Info) { return identifier_of(Info) == name; });
}

template<typename Downcasted, size_t Idx, typename FuncT>
struct PluginMethod;

template<typename Downcasted, size_t Idx, typename RetT, typename... ArgsTs>
struct PluginMethod<Downcasted, Idx, RetT(ArgsTs...)> {
    RetT operator()(ArgsTs... args) {
        auto& downcasted = *reinterpret_cast<Downcasted*>(this);
        return std::get<Idx>(*downcasted.vtable)(downcasted.obj, std::forward<ArgsTs>(args)...);
    }
};

template<typename Downcasted, std::meta::info... FieldInfo>
struct Plugin {
    struct type;

    using tupleoffieldtypes = [:substitute(^^std::tuple, {type_of(FieldInfo)...}):];

    consteval {
        [] <size_t... Idxs> (std::index_sequence<Idxs...>) {
            [] <typename... Ts> (std::type_identity<std::tuple<Ts...>>) {
                define_aggregate(^^type, {
                    data_member_spec(
                        ^^PluginMethod<Downcasted, Idxs, Ts>, 
                        {.name=identifier_of(FieldInfo), .no_unique_address=true}
                    )...
                });
            } (std::type_identity<tupleoffieldtypes>{});
        } (std::make_index_sequence<sizeof...(FieldInfo)>{});
    }
};


template<typename DynT, std::meta::info InsteadOf, typename RetT, typename... ArgsTs>
consteval auto GetVmethod(std::type_identity<RetT(ArgsTs...)>) -> RetT(*)(void*, ArgsTs...) {
    return +[] (void* obj, ArgsTs... args) -> RetT {
        return reinterpret_cast<DynT*>(obj)->[:GetMethodWithName(^^DynT, identifier_of(InsteadOf)):](std::forward<ArgsTs>(args)...);
    };
}

template<std::meta::info... Methods>
using VtableT = std::tuple<VmethodT<typename [:type_of(Methods):]>...>;


template<typename DynT, std::meta::info... Methods>
constexpr const auto kVtable = [] {
    using tpl = [:substitute(^^std::tuple, {type_of(Methods)...}):];
    return [] <typename... Ts> (std::type_identity<Ts...>) {
        return std::tuple(GetVmethod<DynT, Methods>(std::type_identity<typename [:type_of(Methods):]>{})...);
    } (std::type_identity<tpl>{});
} ();


template<std::meta::info... Methods>
struct AnyRefImpl {
    [[no_unique_address]] Plugin<AnyRefImpl, Methods...>::type plugin;
    void* obj;
    const VtableT<Methods...>* vtable;

    AnyRefImpl(auto& obj) {
        *this = obj;
    }

    AnyRefImpl& operator=(const AnyRefImpl&) = default;

    template<typename T> requires (!std::is_same_v<std::decay_t<T>, AnyRefImpl>)
    AnyRefImpl& operator=(T& o) {
        obj = &o;
        vtable = &kVtable<T, Methods...>;
        return *this;
    }

    decltype(plugin)* operator->() {
        return &plugin;
    }
};

template<typename MethodsDescriptor>
using AnyRef = decltype([] <size_t... Idxs> (std::index_sequence<Idxs...>) {
    return std::type_identity<AnyRefImpl<GetMethods(^^MethodsDescriptor)[Idxs]...>>{};
} (std::make_index_sequence<GetMethods(^^MethodsDescriptor).size()>{}))::type;




///////////////////////////////////////////////////////////////////////////////////
#include <print>

struct A {
    double x = 13;

    auto f(int v)->void {
        std::println("A::f, {}, {}", x, v);
    }
    auto g(std::string_view v)->int {
        return static_cast<int>(x + v.size());
    }
};

struct B {
    std::string x = "<someting>";

    auto f(int v)->void {
        std::println("B::f, {}, {}", x, v);
    }
    auto g(std::string_view v)->int {
        return x.size() + v.size();
    }
};

auto main()->int {
    struct CanFAndG {
        auto f(int)->void;
        auto g(std::string_view)->int;
    };
    using anyref = AnyRef<CanFAndG>;
    static_assert(sizeof(anyref) == 16);
    
    A a;
    B b;

    auto x = std::vector<anyref>{ a, b };
    for (auto y : x) {
        y->f(42);
        std::println("g, {}", y->g("blah"));
    }
}
