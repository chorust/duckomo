#pragma once

#include <algorithm>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include "duckomo/compat/duckdb_api.hpp"
#include "duckomo/read_at_file.hpp"

#if DUCKOMO_DUCKDB_API_GENERATION >= 2
#include "duckdb/parallel/async_result.hpp"
#endif

namespace duckdb {
class ClientContext;
namespace duckomo {

#if DUCKOMO_DUCKDB_API_GENERATION >= 2
struct RemoteAsyncState final {
	std::mutex mutex;
	std::exception_ptr exception;
	std::uint64_t active = 0;
	std::uint64_t budget_bytes = 0;
	std::uint64_t pending_lanes = 0;
	std::shared_ptr<ScanMemoryAccount> inflight_account;

	void SetLanes(std::uint64_t count, std::shared_ptr<ScanMemoryAccount> account) {
		std::lock_guard<std::mutex> lock(mutex);
		pending_lanes = count;
		inflight_account = std::move(account);
	}

	void CompleteLane() noexcept {
		std::shared_ptr<ScanMemoryAccount> account;
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (pending_lanes == 0) return;
			if (--pending_lanes == 0) account = std::move(inflight_account);
		}
		ZeroAccount(std::move(account));
	}

	void ReleaseInflightIfComplete() noexcept {
		std::shared_ptr<ScanMemoryAccount> account;
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (pending_lanes == 0) account = std::move(inflight_account);
		}
		ZeroAccount(std::move(account));
	}

private:
	static void ZeroAccount(std::shared_ptr<ScanMemoryAccount> account) noexcept {
		if (!account) return;
		try { account->Set(0); } catch (...) {}
	}
};

struct RemoteReadRange final {
	std::shared_ptr<std::vector<std::uint8_t>> buffer;
	std::uint64_t offset = 0;
	std::uint64_t size = 0;
	std::uint64_t useful_bytes = 0;
};

// A lane executes its requests serially. Scheduling at most N lanes bounds
// concurrency without blocking an executor task on another executor task.
class RemoteReadAsyncLane final : public AsyncTask {
public:
	explicit RemoteReadAsyncLane(std::shared_ptr<RemoteAsyncState> shared_state)
	    : shared_state_(std::move(shared_state)) {}
	~RemoteReadAsyncLane() override { ReleaseAndComplete(); }

	std::vector<unique_ptr<AsyncTask>> tasks;
	void Execute() override {
		for (auto &task : tasks) task->Execute();
		ReleaseAndComplete();
	}

private:
	void ReleaseAndComplete() noexcept {
		tasks.clear();
		tasks.shrink_to_fit();
		if (completed_) return;
		completed_ = true;
		if (shared_state_) shared_state_->CompleteLane();
	}

	std::shared_ptr<RemoteAsyncState> shared_state_;
	bool completed_ = false;
};

class RemoteReadAsyncTask final : public AsyncTask {
public:
	RemoteReadAsyncTask(std::shared_ptr<const ReadAtFile> file,
	                    RemoteReadRange range,
	                    std::shared_ptr<ScanMemoryAccount> decoder_account,
	                    ScanReadPhase phase, std::string variable_path,
	                    std::shared_ptr<RemoteAsyncState> async_state,
	                    std::uint64_t max_request)
	    : file_(std::move(file)), range_(std::move(range)), decoder_account_(std::move(decoder_account)),
	      phase_(phase), variable_path_(std::move(variable_path)),
	      async_state_(std::move(async_state)), max_request_(max_request) {
	}

	void Execute() override {
		{
			std::lock_guard<std::mutex> lock(async_state_->mutex);
			if (async_state_->exception) return;
			++async_state_->active;
			if (file_->Metrics()) file_->Metrics()->RecordRemoteInflight(
			    async_state_->active, async_state_->budget_bytes);
		}
		try {
			for (std::uint64_t done = 0; done < range_.size;) {
				const auto bytes = std::min(max_request_, range_.size - done);
				file_->ReadRange(range_.offset + done, bytes, range_.buffer->data() + done, phase_, variable_path_);
				done += bytes;
			}
			if (file_->Metrics()) file_->Metrics()->RecordRemoteUsefulBytes(range_.useful_bytes);
		} catch (...) {
			std::lock_guard<std::mutex> lock(async_state_->mutex);
			if (!async_state_->exception) async_state_->exception = std::current_exception();
		}
		std::lock_guard<std::mutex> lock(async_state_->mutex);
		--async_state_->active;
	}

	std::uint64_t GetIOSize() const noexcept {
		return range_.size;
	}

private:
	std::shared_ptr<const ReadAtFile> file_;
	RemoteReadRange range_;
	[[maybe_unused]] std::shared_ptr<ScanMemoryAccount> decoder_account_;
	ScanReadPhase phase_;
	std::string variable_path_;
	std::shared_ptr<RemoteAsyncState> async_state_;
	std::uint64_t max_request_;
};
#endif

// Query-scoped evidence from standard file handles. No claim of a snapshot or
// fresh transport probe: HTTPFS owns its buffering, credentials and retries.
class RemoteReadSession final : public std::enable_shared_from_this<RemoteReadSession> {
public:
    static std::shared_ptr<RemoteReadSession> Create(ClientContext &context, std::string uri,
                                                     std::shared_ptr<ScanMetrics> metrics);
    std::unique_ptr<ReadAtFile> Open(ClientContext &context, ScanMetadataStage stage);
    const std::string &Path() const noexcept;
    const std::string &Uri() const noexcept;
    const std::shared_ptr<ScanMetrics> &Metrics() const noexcept;
    void ConfirmIdentity(std::uint64_t size, const std::string &version_tag);
private:
    RemoteReadSession(std::string uri, std::string display_path, std::shared_ptr<ScanMetrics> metrics);
    void RefreshMemoryAccount() const;
    mutable std::mutex mutex_;
    std::string uri_;
    std::string display_path_;
    std::uint64_t size_ = 0;
    std::string version_tag_;
    bool identity_initialized_ = false;
    std::shared_ptr<ScanMetrics> metrics_;
    std::shared_ptr<ScanMemoryAccount> memory_account_;
};
bool IsSupportedRemoteOmUri(const std::string &uri) noexcept;
std::string RedactRemoteUri(const std::string &uri);
} // namespace duckomo
} // namespace duckdb
