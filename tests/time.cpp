#include "record/RecordUtils.h"
#include <cassert>
#include <cstdlib>
#include <ctime>

int main(){
	const int64_t timestamp = 1797436384;
	assert(setenv("TZ", "UTC0", 1) == 0);
	tzset();
	assert(FormatTime(timestamp) == "2026-12-16 15:53:04");

	assert(setenv("TZ", "<+07>-7", 1) == 0);
	tzset();
	assert(FormatTime(timestamp) == "2026-12-16 22:53:04");
	assert(FormatTime(timestamp + 7200) == "2026-12-17 00:53:04");

	assert(setenv("TZ", "EST5", 1) == 0);
	tzset();
	assert(FormatTime(timestamp) == "2026-12-16 10:53:04");
}
