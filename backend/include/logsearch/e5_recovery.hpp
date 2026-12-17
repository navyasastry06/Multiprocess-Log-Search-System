#pragma once
#include <cstddef>
#include <string>

namespace ls {

struct RecoveryStats {
    bool log_existed = false;
    bool truncated_incomplete_tail = false;
    std::size_t surviving_records = 0;
    std::size_t corrupt_lines_removed = 0;
    std::size_t duplicate_records_removed = 0;
    std::size_t indexed_records = 0;
    bool checkpoint_valid = false;
};

// Removes incomplete trailing/corrupt lines and duplicate record IDs, rebuilds the derived index,
// and reports exact surviving vs. indexed record counts.
bool recover_dataset(const std::string& log_path,
                     const std::string& index_path,
                     RecoveryStats& stats,
                     std::string& report);

// Removes a non-newline-terminated final tail/corrupt/duplicate lines and rebuilds the derived index.
bool recover(const std::string& log_path, const std::string& index_path, std::string& report);

// Explicitly removes only the supplied dataset paths (log, index, checkpoint, and lock files).
bool reset_dataset(const std::string& log_path, const std::string& index_path, std::string& error);

}
