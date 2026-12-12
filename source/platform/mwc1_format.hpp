#pragma once

#include <cstdint>

namespace mwc1
{
// The loader keeps sub-triangle batches as empty to preserve batch numbering. Drawn batches must
// contain whole triangles; the GE silently ignores a trailing one or two indices.
inline bool supportedBatchIndexCount(uint32_t count)
{
	return count < 3 || count % 3 == 0;
}
}
