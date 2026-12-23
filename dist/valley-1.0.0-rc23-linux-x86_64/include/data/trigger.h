// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "data/export.h"
#include "data/types.h"

namespace data {

// 共享 topic 列表；复制 Topic_list 只增加引用计数。
class LIBVALLEY_DATA_EXPORT Topic_list
{
public:
    using Container = std::vector<std::string>;
    using const_iterator = Container::const_iterator;

    Topic_list() = default;
    Topic_list(std::initializer_list<std::string> values)
        : data_{make(Container(values))}
    {
    }
    explicit Topic_list(Container values)
        : data_{make(std::move(values))}
    {
    }

    // values 必须已经排序且无重复；用于内部已规范化的子集。
    static Topic_list from_sorted_unique(Container values)
    {
        return Topic_list{std::move(values), Sorted{}};
    }

    Topic_list(const Topic_list&) = default;
    Topic_list(Topic_list&&) noexcept = default;
    Topic_list& operator=(const Topic_list&) = default;
    Topic_list& operator=(Topic_list&&) noexcept = default;

    Topic_list& operator=(std::initializer_list<std::string> values)
    {
        data_ = make(Container(values));
        return *this;
    }

    Topic_list& operator=(Container values)
    {
        data_ = make(std::move(values));
        return *this;
    }

    [[nodiscard]] bool empty() const noexcept
    {
        return !data_ || data_->empty();
    }

    [[nodiscard]] std::size_t size() const noexcept
    {
        return data_ ? data_->size() : 0;
    }

    [[nodiscard]] const std::string& front() const { return data_->front(); }
    [[nodiscard]] const std::string& operator[](std::size_t index) const
    {
        return (*data_)[index];
    }

    [[nodiscard]] const_iterator begin() const noexcept
    {
        return data_ ? data_->begin() : empty_container().begin();
    }
    [[nodiscard]] const_iterator end() const noexcept
    {
        return data_ ? data_->end() : empty_container().end();
    }

    [[nodiscard]] const Container& values() const noexcept
    {
        return data_ ? *data_ : empty_container();
    }
private:
    struct Sorted
    {
    };

    Topic_list(Container values, Sorted)
        : data_{std::make_shared<const Container>(std::move(values))}
    {
    }

    static std::shared_ptr<const Container> make(Container values)
    {
        std::sort(values.begin(), values.end());
        values.erase(std::unique(values.begin(), values.end()), values.end());
        return std::make_shared<const Container>(std::move(values));
    }

    static const Container& empty_container()
    {
        static const Container empty;
        return empty;
    }

    std::shared_ptr<const Container> data_;
};

// 触发事件：描述一次录制窗口及其关联文件。
class LIBVALLEY_DATA_EXPORT Trigger
{
public:
    using Ptr = std::unique_ptr<Trigger>;

    const std::string name;
    const std::string origin;

    const Time_point trigger_time;
    const Time_point start_time;
    const Time_point end_time;

    // record() 时由 Session_clock 绑定，用于不受 UTC 跳变影响的窗口判断。
    Steady_time start_steady{};
    Steady_time end_steady{};

    // Recorder 级 Trigger 序号。
    std::uint64_t sequence = 0;
    std::vector<std::string> files;
    std::string manifest_file;
    std::string status = "COMPLETE";

    std::string description;
    Topic_list topic;

    Trigger(const std::string& name, const std::string& origin,
            std::chrono::milliseconds trigger_time_point, std::size_t before_sec,
            std::size_t after_sec);

    Trigger(const Trigger&) = delete;
    Trigger& operator=(const Trigger&) = delete;

    [[nodiscard]] std::chrono::milliseconds trigger_time_ms() const;
    [[nodiscard]] std::size_t before_sec() const;
    [[nodiscard]] std::size_t after_sec() const;

    [[nodiscard]] static Ptr make_unique(const std::string& name,
                                         const std::string& origin,
                                         std::chrono::milliseconds trigger_time_point,
                                         std::size_t before_sec,
                                         std::size_t after_sec);

    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static Ptr from_string(const std::string& str);
    [[nodiscard]] Ptr clone() const;
};

}  // namespace data
