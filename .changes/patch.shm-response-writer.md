Improved Linux throughput for concurrent small HTTP replies by letting the host writer send responses completed over shared memory. Each worker continues to handle one request at a time.
