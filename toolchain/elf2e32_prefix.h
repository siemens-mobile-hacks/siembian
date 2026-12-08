/* elf2e32 uses the pre-standard std::hash_map and std::hash_set, which libstdc++ keeps in __gnu_cxx. */
#include <ext/hash_map>
#include <ext/hash_set>

namespace std {
#if __cplusplus < 201103L
using __gnu_cxx::hash;
#endif
using __gnu_cxx::hash_map;
using __gnu_cxx::hash_set;
}
