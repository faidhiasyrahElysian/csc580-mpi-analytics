#include <mpi.h>
#include <iostream>
#include <vector>
#include <random>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <string>

void log_csv(const std::string& filename, int num_procs, size_t N,
             const std::string& task, double total_ms, double comm_ms) {
    bool write_header = false;
    {
        std::ifstream check(filename);
        write_header = !check.good() || check.peek() == std::ifstream::traits_type::eof();
    }
    std::ofstream out(filename, std::ios::app);
    if (!out) return;
    if (write_header) {
        out << "mode,procs,N,task,time_ms,comm_ms\n";
    }
    out << "mpi," << num_procs << "," << N << "," << task << ","
        << std::fixed << std::setprecision(3) << total_ms << ","
        << comm_ms << "\n";
}

int main(int argc, char* argv[]) {
    MPI_Init(&argc, &argv);

    int rank = 0, size = 1;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    size_t N = 1000000;
    int num_bins = 10;
    size_t window_size = 5;

    if (rank == 0) {
        if (argc >= 2) N = std::stoull(argv[1]);
        if (argc >= 3) num_bins = std::stoi(argv[2]);
        if (argc >= 4) window_size = std::stoull(argv[3]);
    }

    // Broadcast parameters to all nodes
    unsigned long long N_ull = static_cast<unsigned long long>(N);
    unsigned long long win_ull = static_cast<unsigned long long>(window_size);
    MPI_Bcast(&N_ull, 1, MPI_UNSIGNED_LONG_LONG, 0, MPI_COMM_WORLD);
    MPI_Bcast(&num_bins, 1, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Bcast(&win_ull, 1, MPI_UNSIGNED_LONG_LONG, 0, MPI_COMM_WORLD);
    N = static_cast<size_t>(N_ull);
    window_size = static_cast<size_t>(win_ull);

    const std::string csv_file = "mpi_timings.csv";

    // Calculate counts and displacements for MPI_Scatterv (handles N not divisible by size)
    std::vector<int> sendcounts(size), displs(size);
    size_t base_count = N / size;
    size_t remainder = N % size;
    int offset = 0;
    for (int i = 0; i < size; ++i) {
        sendcounts[i] = static_cast<int>(base_count + (static_cast<size_t>(i) < remainder ? 1 : 0));
        displs[i] = offset;
        offset += sendcounts[i];
    }
    int local_n = sendcounts[rank];

    std::vector<double> data, data_col2;
    double gen_ms = 0.0;

    if (rank == 0) {
        std::cout << "=== MPI Parallel Data Analytics ===\n";
        std::cout << "Processes      : " << size << "\n";
        std::cout << "Dataset size N : " << N << "\n";
        std::cout << "Histogram bins : " << num_bins << "\n";
        std::cout << "Moving window  : " << window_size << "\n\n";

        double t_gen_start = MPI_Wtime();
        data.resize(N);
        data_col2.resize(N);

        std::mt19937_64 rng(42);
        std::normal_distribution<double> dist(5000.0, 1500.0);
        std::normal_distribution<double> noise(0.0, 300.0);

        for (size_t i = 0; i < N; ++i) {
            double val = dist(rng);
            data[i] = val;
            data_col2[i] = 0.75 * val + noise(rng);
        }
        gen_ms = (MPI_Wtime() - t_gen_start) * 1000.0;
        std::cout << "[Setup] Data Generation : " << std::fixed << std::setprecision(3) << gen_ms << " ms\n\n";
    }

    std::vector<double> local_data(local_n);
    std::vector<double> local_col2(local_n);

    MPI_Barrier(MPI_COMM_WORLD);
    double t_total_start = MPI_Wtime();

    // Scatter data chunks to all ranks
    double t_scat_start = MPI_Wtime();
    MPI_Scatterv(rank == 0 ? data.data() : nullptr, sendcounts.data(), displs.data(), MPI_DOUBLE,
                 local_data.data(), local_n, MPI_DOUBLE, 0, MPI_COMM_WORLD);
    MPI_Scatterv(rank == 0 ? data_col2.data() : nullptr, sendcounts.data(), displs.data(), MPI_DOUBLE,
                 local_col2.data(), local_n, MPI_DOUBLE, 0, MPI_COMM_WORLD);
    double scatter_ms = (MPI_Wtime() - t_scat_start) * 1000.0;

    // ---------------------------------------------------------
    // Task 1: Basic Statistics (mean, variance, std dev, min, max)
    // ---------------------------------------------------------
    MPI_Barrier(MPI_COMM_WORLD);
    double t1_start = MPI_Wtime();

    double local_sum = 0.0;
    double local_min = local_data[0];
    double local_max = local_data[0];
    for (int i = 0; i < local_n; ++i) {
        double v = local_data[i];
        local_sum += v;
        if (v < local_min) local_min = v;
        if (v > local_max) local_max = v;
    }

    double tc1 = MPI_Wtime();
    double global_sum = 0.0, global_min = 0.0, global_max = 0.0;
    MPI_Reduce(&local_sum, &global_sum, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    MPI_Reduce(&local_min, &global_min, 1, MPI_DOUBLE, MPI_MIN, 0, MPI_COMM_WORLD);
    MPI_Reduce(&local_max, &global_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);

    double mean = (rank == 0) ? (global_sum / static_cast<double>(N)) : 0.0;
    MPI_Bcast(&mean, 1, MPI_DOUBLE, 0, MPI_COMM_WORLD);
    double comm1_ms = (MPI_Wtime() - tc1) * 1000.0;

    double local_sq_diff = 0.0;
    for (int i = 0; i < local_n; ++i) {
        double diff = local_data[i] - mean;
        local_sq_diff += diff * diff;
    }

    double tc1b = MPI_Wtime();
    double global_sq_diff = 0.0;
    MPI_Reduce(&local_sq_diff, &global_sq_diff, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    double variance = 0.0, std_dev = 0.0;
    if (rank == 0) {
        variance = global_sq_diff / static_cast<double>(N);
        std_dev = std::sqrt(variance);
    }
    MPI_Bcast(&std_dev, 1, MPI_DOUBLE, 0, MPI_COMM_WORLD);
    MPI_Bcast(&global_min, 1, MPI_DOUBLE, 0, MPI_COMM_WORLD);
    MPI_Bcast(&global_max, 1, MPI_DOUBLE, 0, MPI_COMM_WORLD);
    comm1_ms += (MPI_Wtime() - tc1b) * 1000.0;

    double t1_ms = (MPI_Wtime() - t1_start) * 1000.0;

    if (rank == 0) {
        std::cout << "[Task 1] Basic Statistics (" << t1_ms << " ms, comm: " << comm1_ms << " ms)\n"
                  << "  Mean     : " << mean << "\n"
                  << "  Variance : " << variance << "\n"
                  << "  Std Dev  : " << std_dev << "\n"
                  << "  Min      : " << global_min << "\n"
                  << "  Max      : " << global_max << "\n\n";
        log_csv(csv_file, size, N, "BasicStats", t1_ms, comm1_ms);
    }

    // ---------------------------------------------------------
    // Task 2: Histogram Generation
    // ---------------------------------------------------------
    MPI_Barrier(MPI_COMM_WORLD);
    double t2_start = MPI_Wtime();

    std::vector<unsigned long long> local_hist(num_bins, 0);
    std::vector<unsigned long long> global_hist(num_bins, 0);
    double range = global_max - global_min;
    double bin_width = (range > 0.0) ? (range / num_bins) : 1.0;

    for (int i = 0; i < local_n; ++i) {
        int bin = static_cast<int>((local_data[i] - global_min) / bin_width);
        if (bin >= num_bins) bin = num_bins - 1;
        if (bin < 0) bin = 0;
        local_hist[bin]++;
    }

    double tc2 = MPI_Wtime();
    MPI_Reduce(local_hist.data(), global_hist.data(), num_bins, MPI_UNSIGNED_LONG_LONG, MPI_SUM, 0, MPI_COMM_WORLD);
    double comm2_ms = (MPI_Wtime() - tc2) * 1000.0;
    double t2_ms = (MPI_Wtime() - t2_start) * 1000.0;

    if (rank == 0) {
        std::cout << "[Task 2] Histogram Generation (" << t2_ms << " ms, comm: " << comm2_ms << " ms)\n  Bins: ";
        for (int b = 0; b < num_bins; ++b) {
            std::cout << global_hist[b] << (b + 1 < num_bins ? " | " : "\n\n");
        }
        log_csv(csv_file, size, N, "Histogram", t2_ms, comm2_ms);
    }

    // ---------------------------------------------------------
    // Task 3: Distributed Sorting (local sort + gather & k-way merge on Rank 0)
    // ---------------------------------------------------------
    MPI_Barrier(MPI_COMM_WORLD);
    double t3_start = MPI_Wtime();

    std::vector<double> local_sorted = local_data;
    std::sort(local_sorted.begin(), local_sorted.end());

    double tc3 = MPI_Wtime();
    std::vector<double> gathered_sorted;
    if (rank == 0) gathered_sorted.resize(N);
    MPI_Gatherv(local_sorted.data(), local_n, MPI_DOUBLE,
                rank == 0 ? gathered_sorted.data() : nullptr,
                sendcounts.data(), displs.data(), MPI_DOUBLE, 0, MPI_COMM_WORLD);
    double comm3_ms = (MPI_Wtime() - tc3) * 1000.0;

    if (rank == 0) {
        // In-place merge of the sorted chunks
        for (int i = 1; i < size; ++i) {
            std::inplace_merge(gathered_sorted.begin(),
                               gathered_sorted.begin() + displs[i],
                               gathered_sorted.begin() + displs[i] + sendcounts[i]);
        }
    }
    double t3_ms = (MPI_Wtime() - t3_start) * 1000.0;

    if (rank == 0) {
        std::cout << "[Task 3] Sorting (" << t3_ms << " ms, comm: " << comm3_ms << " ms)\n"
                  << "  First 3 : " << gathered_sorted[0] << ", " << gathered_sorted[1] << ", " << gathered_sorted[2] << "\n"
                  << "  Last 3  : " << gathered_sorted[N-3] << ", " << gathered_sorted[N-2] << ", " << gathered_sorted[N-1] << "\n\n";
        log_csv(csv_file, size, N, "Sorting", t3_ms, comm3_ms);
    }

    // ---------------------------------------------------------
    // Task 4: Pearson Correlation
    // ---------------------------------------------------------
    MPI_Barrier(MPI_COMM_WORLD);
    double t4_start = MPI_Wtime();

    double local_sx = 0.0, local_sy = 0.0;
    for (int i = 0; i < local_n; ++i) {
        local_sx += local_data[i];
        local_sy += local_col2[i];
    }

    double tc4 = MPI_Wtime();
    double global_sx = 0.0, global_sy = 0.0;
    MPI_Reduce(&local_sx, &global_sx, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    MPI_Reduce(&local_sy, &global_sy, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    double mean_x = (rank == 0) ? (global_sx / static_cast<double>(N)) : 0.0;
    double mean_y = (rank == 0) ? (global_sy / static_cast<double>(N)) : 0.0;
    MPI_Bcast(&mean_x, 1, MPI_DOUBLE, 0, MPI_COMM_WORLD);
    MPI_Bcast(&mean_y, 1, MPI_DOUBLE, 0, MPI_COMM_WORLD);
    double comm4_ms = (MPI_Wtime() - tc4) * 1000.0;

    double local_num = 0.0, local_dx = 0.0, local_dy = 0.0;
    for (int i = 0; i < local_n; ++i) {
        double dx = local_data[i] - mean_x;
        double dy = local_col2[i] - mean_y;
        local_num += dx * dy;
        local_dx += dx * dx;
        local_dy += dy * dy;
    }

    double tc4b = MPI_Wtime();
    double global_num = 0.0, global_dx = 0.0, global_dy = 0.0;
    MPI_Reduce(&local_num, &global_num, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    MPI_Reduce(&local_dx, &global_dx, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    MPI_Reduce(&local_dy, &global_dy, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    comm4_ms += (MPI_Wtime() - tc4b) * 1000.0;

    double t4_ms = (MPI_Wtime() - t4_start) * 1000.0;

    if (rank == 0) {
        double pearson_r = global_num / std::sqrt(global_dx * global_dy);
        std::cout << "[Task 4] Pearson Correlation (" << t4_ms << " ms, comm: " << comm4_ms << " ms)\n"
                  << "  r = " << std::setprecision(6) << pearson_r << "\n\n";
        log_csv(csv_file, size, N, "PearsonCorrelation", t4_ms, comm4_ms);
    }

    // ---------------------------------------------------------
    // Task 5: Moving Average (with halo exchange between ranks)
    // ---------------------------------------------------------
    MPI_Barrier(MPI_COMM_WORLD);
    double t5_start = MPI_Wtime();

    int halo_len = static_cast<int>(window_size) - 1;
    std::vector<double> halo_recv(halo_len, 0.0);

    double tc5 = MPI_Wtime();
    // Send last (window_size - 1) elements to rank + 1; receive from rank - 1
    if (rank < size - 1 && halo_len > 0) {
        MPI_Send(local_data.data() + (local_n - halo_len), halo_len, MPI_DOUBLE, rank + 1, 0, MPI_COMM_WORLD);
    }
    if (rank > 0 && halo_len > 0) {
        MPI_Recv(halo_recv.data(), halo_len, MPI_DOUBLE, rank - 1, 0, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    }
    double comm5_ms = (MPI_Wtime() - tc5) * 1000.0;

    std::vector<double> ext_data;
    if (rank > 0) {
        ext_data.reserve(halo_len + local_n);
        ext_data.insert(ext_data.end(), halo_recv.begin(), halo_recv.end());
        ext_data.insert(ext_data.end(), local_data.begin(), local_data.end());
    } else {
        ext_data = local_data;
    }

    size_t local_out_n = (ext_data.size() >= window_size) ? (ext_data.size() - window_size + 1) : 0;
    std::vector<double> local_mavg(local_out_n);
    if (local_out_n > 0) {
        double wsum = 0.0;
        for (size_t i = 0; i < window_size; ++i) wsum += ext_data[i];
        local_mavg[0] = wsum / static_cast<double>(window_size);
        for (size_t i = window_size; i < ext_data.size(); ++i) {
            wsum += ext_data[i] - ext_data[i - window_size];
            local_mavg[i - window_size + 1] = wsum / static_cast<double>(window_size);
        }
    }

    double first_mavg = (rank == 0 && local_out_n > 0) ? local_mavg.front() : 0.0;
    double last_mavg = (rank == size - 1 && local_out_n > 0) ? local_mavg.back() : 0.0;
    if (rank == size - 1 && size > 1) {
        MPI_Send(&last_mavg, 1, MPI_DOUBLE, 0, 1, MPI_COMM_WORLD);
    } else if (rank == 0 && size > 1) {
        MPI_Recv(&last_mavg, 1, MPI_DOUBLE, size - 1, 1, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    }

    double t5_ms = (MPI_Wtime() - t5_start) * 1000.0;

    if (rank == 0) {
        size_t total_out = (N >= window_size) ? (N - window_size + 1) : 0;
        std::cout << "[Task 5] Moving Average (" << std::setprecision(3) << t5_ms << " ms, comm: " << comm5_ms << " ms)\n"
                  << "  Output length : " << total_out << "\n"
                  << "  First value   : " << first_mavg << "\n"
                  << "  Last value    : " << last_mavg << "\n\n";
        log_csv(csv_file, size, N, "MovingAverage", t5_ms, comm5_ms);
    }

    // ---------------------------------------------------------
    // Task 6: Outlier Detection (Z-score, |Z| > 3)
    // ---------------------------------------------------------
    MPI_Barrier(MPI_COMM_WORLD);
    double t6_start = MPI_Wtime();

    unsigned long long local_outliers = 0;
    if (std_dev > 0.0) {
        for (int i = 0; i < local_n; ++i) {
            double z = std::abs((local_data[i] - mean) / std_dev);
            if (z > 3.0) local_outliers++;
        }
    }

    double tc6 = MPI_Wtime();
    unsigned long long global_outliers = 0;
    MPI_Reduce(&local_outliers, &global_outliers, 1, MPI_UNSIGNED_LONG_LONG, MPI_SUM, 0, MPI_COMM_WORLD);
    double comm6_ms = (MPI_Wtime() - tc6) * 1000.0;
    double t6_ms = (MPI_Wtime() - t6_start) * 1000.0;

    double total_ms = (MPI_Wtime() - t_total_start) * 1000.0;

    if (rank == 0) {
        std::cout << "[Task 6] Outlier Detection (" << t6_ms << " ms, comm: " << comm6_ms << " ms)\n"
                  << "  Outliers (|Z| > 3) : " << global_outliers << "\n\n";
        log_csv(csv_file, size, N, "OutlierDetection", t6_ms, comm6_ms);

        double total_comm_ms = scatter_ms + comm1_ms + comm2_ms + comm3_ms + comm4_ms + comm5_ms + comm6_ms;
        std::cout << "=== Total MPI Analytics Time: " << total_ms << " ms (Total Comm: " << total_comm_ms << " ms) ===\n";
        std::cout << "Timings appended to: " << csv_file << "\n";
        log_csv(csv_file, size, N, "Total", total_ms, total_comm_ms);
    }

    MPI_Finalize();
    return 0;
}
