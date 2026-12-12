#include <string>
#include <vector>

#include "components/misc/types.hpp"
#include <zlib.h>

bool packText(const std::string& text, std::vector<u8>& out)
{
	z_stream z = {};
	if (deflateInit2(&z, 1, Z_DEFLATED, 12, 5, Z_DEFAULT_STRATEGY) != Z_OK)
		return false;
	out.resize(deflateBound(&z, text.size()));
	z.next_in = (Bytef*)text.data();
	z.avail_in = text.size();
	z.next_out = out.data();
	z.avail_out = out.size();
	int rc = deflate(&z, Z_FINISH);
	out.resize(z.total_out);
	deflateEnd(&z);
	if (rc != Z_STREAM_END)
	{
		out.clear();
		return false;
	}
	out.shrink_to_fit();
	return true;
}

bool unpackText(const u8* in, size_t inLen, u32 raw, std::string& out)
{
	if ((!in && inLen != 0) || raw == 0)
		return false;
	out.assign(raw, '\0');
	z_stream z = {};
	if (inflateInit(&z) != Z_OK)
		return false;
	z.next_in = (Bytef*)in;
	z.avail_in = inLen;
	z.next_out = (Bytef*)&out[0];
	z.avail_out = raw;
	int rc = inflate(&z, Z_FINISH);
	bool ok = rc == Z_STREAM_END && z.total_out == raw;
	inflateEnd(&z);
	return ok;
}
