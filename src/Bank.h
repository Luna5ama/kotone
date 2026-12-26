#pragma once
#include <miniz.h>
#include <unordered_set>

constexpr size_t BankLimit = 64 * 1024 * 1024;

// Never extract paths to the filesystem. A reader owns its miniz cursor, so
// host state saves and preset switches can share immutable compressed bytes.
struct ZipReader {
  mz_zip_archive zip{};
  explicit ZipReader(const std::string &bytes) {
    require(mz_zip_reader_init_mem(&zip, bytes.data(), bytes.size(), 0));
  }
  ZipReader(const ZipReader &) = delete;
  ~ZipReader() { mz_zip_reader_end(&zip); }
  void validate() {
    auto count = mz_zip_reader_get_num_files(&zip);
    require(count <= 4096);
    std::unordered_set<std::string> names;
    size_t left = BankLimit;
    for (unsigned i = 0; i < count; ++i) {
      mz_zip_archive_file_stat info;
      require(mz_zip_reader_file_stat(&zip, i, &info));
      require(info.m_uncomp_size <= left && !info.m_is_encrypted &&
              (info.m_method == 0 || info.m_method == 8) &&
              mz_zip_reader_get_filename(&zip, i, nullptr, 0) ==
                  strlen(info.m_filename) + 1 &&
              names.insert(info.m_filename).second);
      left -= size_t(info.m_uncomp_size);
    }
  }
  int index(const std::string &name) {
    require(name.find('\0') == std::string::npos);
    int i = mz_zip_reader_locate_file(&zip, name.c_str(), nullptr,
                                      MZ_ZIP_FLAG_CASE_SENSITIVE);
    require(i >= 0);
    return i;
  }
  std::string read(const std::string &name) {
    int i = index(name);
    mz_zip_archive_file_stat info;
    require(mz_zip_reader_file_stat(&zip, i, &info) &&
            info.m_uncomp_size <= BankLimit);
    std::string bytes(size_t(info.m_uncomp_size), 0);
    require(
        mz_zip_reader_extract_to_mem(&zip, i, bytes.data(), bytes.size(), 0));
    return bytes;
  }
};

struct ZipWriter {
  mz_zip_archive zip{};
  ZipWriter() { require(mz_zip_writer_init_heap(&zip, 0, 0)); }
  ZipWriter(const ZipWriter &) = delete;
  ~ZipWriter() { mz_zip_writer_end(&zip); }
  void add(const std::string &name, const std::string &bytes) {
    require(mz_zip_writer_add_mem(&zip, name.c_str(), bytes.data(),
                                  bytes.size(), 6));
  }
  std::string finish() {
    void *data = nullptr;
    size_t size = 0;
    require(mz_zip_writer_finalize_heap_archive(&zip, &data, &size));
    std::unique_ptr<void, decltype(&mz_free)> owner(data, mz_free);
    require(size <= BankLimit);
    return std::string(static_cast<char *>(data), size);
  }
};

struct Bank {
  Json manifest;
  std::shared_ptr<const std::string> archive;
  Bank(Json data, std::shared_ptr<const std::string> bytes = {})
      : manifest(std::move(data)), archive(std::move(bytes)) {}
  static Bank parse(std::string bytes, Json *state = nullptr) {
    require(bytes.size() <= BankLimit);
    if (!bytes.starts_with("PK")) {
      auto data = Json::parse(bytes);
      if (!state)
        return data;
      *state = std::move(data);
      return std::move(state->at("pack"));
    }
    auto source = std::make_shared<const std::string>(std::move(bytes));
    ZipReader reader(*source);
    reader.validate();
    auto data = Json::parse(reader.read("manifest.json"));
    require(data.at("containerVersion") == 1);
    // Check every reference before accepting a bank. Later state saves copy
    // compressed entries verbatim, including targets we never execute here.
    std::unordered_set<std::string> refs;
    auto checkRef = [&](const Json &ref) {
      auto &name = ref.get_ref<const std::string &>();
      require(name.starts_with("modules/") && refs.insert(name).second);
      reader.index(name);
    };
    for (auto &m : data.at("modules")) {
      if (data.at("formatVersion") == 1) {
        checkRef(m);
      } else {
        checkRef(m.at("wasm"));
        if (m.contains("bitcode")) {
          require(m.at("bitcode").is_object());
          for (auto &ref : m.at("bitcode"))
            checkRef(ref);
        }
      }
    }
    if (state)
      *state = Json::parse(reader.read("state.json"));
    return {std::move(data), source};
  }
  static Bank load(std::istream &file) {
    file.seekg(0, std::ios::end);
    auto size = file.tellg();
    require(size >= 0 && size <= std::streamoff(BankLimit));
    std::string bytes(size_t(size), 0);
    file.seekg(0);
    require(bool(file.read(bytes.data(), size)));
    return parse(std::move(bytes));
  }
  std::string encode(const Json *state = nullptr) const {
    ZipWriter writer;
    auto data = manifest;
    data["containerVersion"] = 1;
    std::unique_ptr<ZipReader> reader;
    if (archive)
      reader = std::make_unique<ZipReader>(*archive);
    int n = 0;
    for (auto &m : data.at("modules")) {
      auto base = "modules/" + std::to_string(n++) + "/";
      auto put = [&](Json &ref, const std::string &file) {
        auto &s = ref.get_ref<const std::string &>();
        if (reader) {
          require(s.starts_with("modules/"));
          require(mz_zip_writer_add_from_zip_reader(&writer.zip, &reader->zip,
                                                    reader->index(s)));
        } else {
          writer.add(base + file, decodeHex(s));
          ref = base + file;
        }
      };
      if (data.at("formatVersion") == 1) {
        put(m, "native.bc");
      } else {
        put(m.at("wasm"), "portable.wasm");
        if (m.contains("bitcode"))
          for (auto &[target, ref] : m.at("bitcode").items()) {
            require(target.find_first_not_of(
                        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ01"
                        "23456789_.+-") == std::string::npos);
            put(ref, target + ".bc");
          }
      }
    }
    writer.add("manifest.json", data.dump());
    if (state)
      writer.add("state.json", state->dump());
    auto result = writer.finish();
    ZipReader verify(result);
    verify.validate();
    return result;
  }
};
