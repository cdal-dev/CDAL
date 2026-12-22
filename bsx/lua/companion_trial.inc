// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Private Traveling Party gates, included only by the optional adapter.
// Use the BSX host's CDAL C ABI even when compiling the local movement pilot.
namespace companion_trial {
inline std::string build() {
    const char* name = cdal_build_name();
    return name ? name : "";
}

class Feature {
    const char* owner_;
    const char* feature_;
    std::vector<uint32_t> ids_;
public:
    Feature(const char* owner, const char* feature) : owner_(owner), feature_(feature) {}
    bool require(std::initializer_list<uint32_t> ids, std::string* missing) {
        ids_.assign(ids);
        char why[2048]{};
        const auto count = static_cast<uint32_t>(ids_.size());
        const bool ok = cdal_require(ids_.data(), count, why, sizeof why) == CDAL_OK;
        *missing = why;
        if (ok) report_cdal_feature_ids(owner_, feature_, true, "", ids_.data(), count);
        else off("missing on " + build() + ": " + why);
        return ok;
    }
    void off(const std::string& reason) const {
        report_cdal_feature_ids(owner_, feature_, false, reason.c_str(), ids_.data(),
                                static_cast<uint32_t>(ids_.size()));
    }
};

// One local pack per installer. No scanning, no other build and no site
// without verified status. All addresses remain subject to the site's own checks.
class Pack {
    cdal_pack* handle_ = nullptr;
public:
    Pack() = default;
    Pack(const Pack&) = delete;
    Pack& operator=(const Pack&) = delete;
    ~Pack() { if (handle_) cdal_pack_close(handle_); }

    bool open() {
        cdal_init_options options{};
        options.struct_size = sizeof options;
        options.allow_scan = 0;
        return !handle_ && cdal_pack_open("traveling-party", &options, &handle_) == CDAL_OK && handle_;
    }
    bool matches() const {
        if (!handle_ || !cdal_build_matched() || !cdal_pack_build_matched(handle_)) return false;
        const auto* name = cdal_pack_build_name(handle_);
        return name && *name && name == build();
    }
    bool require(std::initializer_list<uint32_t> ids, std::string* missing) const {
        char why[2048]{};
        const bool ok = handle_ && cdal_pack_require(handle_, ids.begin(), static_cast<uint32_t>(ids.size()),
                                                     why, sizeof why) == CDAL_OK;
        *missing = why;
        return ok;
    }
    bool verified(uint32_t id) const {
        cdal_entry_info info{};
        info.struct_size = sizeof info;
        return handle_ && cdal_pack_lookup(handle_, id, &info) == CDAL_OK && info.status == CDAL_STATUS_VERIFIED;
    }
    uintptr_t address(uint32_t id) const { return handle_ ? cdal_pack_address(handle_, id) : 0; }
};
} // namespace companion_trial
