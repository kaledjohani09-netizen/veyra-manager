# Sourced by build.sh and test.sh: the three C++ files need these few names of the standard library, which the console
# toolkit does not have.
mkdir -p /tmp/std
echo "#include <string.h>
namespace std { using ::memcpy; using ::memset; }" > /tmp/std/cstring
echo "#include <stdint.h>" > /tmp/std/cstdint
echo "#include <stdint.h>
namespace std { template <typename T> struct numeric_limits {
static constexpr bool neg = T(-1) < T(0);
static constexpr T max() { return neg ? T((uint64_t(1) << (sizeof(T) * 8 - 1)) - 1) : T(-1); }
static constexpr T min() { return neg ? T(-max() - 1) : T(0); }
}; }" > /tmp/std/limits
cxx="-std=c++20 -O2 -w -fno-exceptions -fno-rtti -nostdinc++ -isystem /tmp/std -Iterceiros"
moved="hde64 hotpatch x64_relocator"
sqlite="-Os -w -DSQLITE_THREADSAFE=1 -DSQLITE_TEMP_STORE=2 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED -DSQLITE_OMIT_JSON -DSQLITE_OMIT_WAL -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_DQS=0"
