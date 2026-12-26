#pragma once

/* Extensions the tool can extract. New archives are oxz, zip, tar wrappers, or 7z. */
static const wchar_t* kOxzExtractExts[] = {
	L".oxz", L".tar.lz4", L".tar.gz", L".tar.gzip", L".tar.bz2", L".tar.bzip2", L".tar.bzip",
	L".tar.xz", L".tar.zst", L".tar.zstd", L".tar.lzma", L".tar.lz", L".tar.br", L".tar.brotli", L".tar.Z",
	L".tgz", L".tbz2", L".tbz", L".tb2", L".txz", L".tzst", L".tzstd", L".tlz4", L".tlzma", L".tlz", L".tbr", L".taz",
	L".lz4", L".zst", L".zstd", L".bz2", L".lzma", L".lz", L".br", L".Z",
	L".cab", L".iso", L".wim", L".tar",
	L".zip", L".rar", L".7z", L".xz", L".gz",
	L".lzh", L".lha", L".arj",
	NULL
};
