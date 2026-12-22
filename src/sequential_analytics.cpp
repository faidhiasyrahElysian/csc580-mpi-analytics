#include <iostream>
#include <vector>
#include <random>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <string>
#include <numeric>

using Clock = std::chrono::high_resolution_clock;

// Helper to measure elapsed milliseconds
double elapsed_ms(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

// Helper to append a row to the CSV log
void log_csv(const std::string& filename, size_t N, const std::string& task, double ms) {
    bool write_header = false;
    {
        std::ifstream check(filename);
        write_header = !check.good() || check.peek() == std::ifstream::traits_type::eof();
    }

    std::ofstream out(filename, std::ios::app);
    if (!out) {
        std::cerr << "Warning: Could not open CSV file " << filename << "\n";
        return;
    }
    if (write_header) {
        out << "mode,N,task,time_ms\n";
    }
    out << "sequential," << N << "," << task << "," << std::fixed << std::setprecision(3) << ms << "\n";
}

int main(int argc, char* argv[]) {
    // 1. Read dataset size N from command-line argument (default: 1,000,000)
    size_t N = 1000000;
    int num_bins = 10;
    size_t window_size = 5;

    if (argc >= 2) N = std::stoull(argv[1]);
    if (argc >= 3) num_bins = std::stoi(argv[2]);
    if (argc >= 4) window_size = std::stoull(argv[3]);

    const std::string csv_file = "sequential_timings.csv";

    std::cout << "=== Sequential Data Analytics ===\n";
    std::cout << "Dataset size N : " << N << "\n";
    std::cout << "Histogram bins : " << num_bins << "\n";
    std::cout << "Moving window  : " << window_size << "\n\n";

    // 2. Generate reproducible synthetic dataset (seed = 42)
    auto t_gen_start = Clock::now();
    std::vector<double> data(N);
    std::vector<double> data_col2(N); // Second column for Pearson correlation

        std::mt19937_64 rng(42);
    std::normal_distribution<double> dist(5000.0, 1500.0); // mean = 5000, std dev = 1500
    std::normal_distribution<double> noise(0.0, 300.0);

    for (size_t i = 0; i < N; ++i) {
        double val = dist(rng);
        data[i] = val;
        // Correlated second column for meaningful Pearson r
        data_col2[i] = 0.75 * val + noise(rng);
    }

    auto t_gen_end = Clock::now();
    double gen_ms = elapsed_ms(t_gen_start, t_gen_end);
    std::cout << "[Setup] Data Generation : " << std::fixed << std::setprecision(3) << gen_ms << " ms\n\n";

    auto t_total_start = Clock::now();

    // ---------------------------------------------------------
    // Task 1: Basic Statistics (mean, variance, std dev, min, max)
    // ---------------------------------------------------------
    auto t1_start = Clock::now();
    double sum = 0.0;
    double min_val = data[0];
    double max_val = data[0];

    for (size_t i = 0; i < N; ++i) {
        double v = data[i];
        sum += v;
        if (v < min_val) min_val = v;
        if (v > max_val) max_val = v;
    }
    double mean = sum / static_cast<double>(N);

    double sq_diff_sum = 0.0;
    for (size_t i = 0; i < N; ++i) {
        double diff = data[i] - mean;
        sq_diff_sum += diff * diff;
    }
    double variance = sq_diff_sum / static_cast<double>(N);
    double std_dev = std::sqrt(variance);
    auto t1_end = Clock::now();
    double t1_ms = elapsed_ms(t1_start, t1_end);

    std::cout << "[Task 1] Basic Statistics (" << t1_ms << " ms)\n"
              << "  Mean     : " << mean << "\n"
              << "  Variance : " << variance << "\n"
              << "  Std Dev  : " << std_dev << "\n"
              << "  Min      : " << min_val << "\n"
              << "  Max      : " << max_val << "\n\n";
    log_csv(csv_file, N, "BasicStats", t1_ms);

    // ---------------------------------------------------------
    // Task 2: Histogram Generation (configurable bin count)
    // ---------------------------------------------------------
    auto t2_start = Clock::now();
    std::vector<size_t> histogram(num_bins, 0);
    double range = max_val - min_val;
    double bin_width = (range > 0.0) ? (range / num_bins) : 1.0;

    for (size_t i = 0; i < N; ++i) {
        int bin = static_cast<int>((data[i] - min_val) / bin_width);
        if (bin >= num_bins) bin = num_bins - 1;
        if (bin < 0) bin = 0;
        histogram[bin]++;
    }
    auto t2_end = Clock::now();
    double t2_ms = elapsed_ms(t2_start, t2_end);

    std::cout << "[Task 2] Histogram Generation (" << t2_ms << " ms)\n  Bins: ";
    for (int b = 0; b < num_bins; ++b) {
        std::cout << histogram[b] << (b + 1 < num_bins ? " | " : "\n\n");
    }
    log_csv(csv_file, N, "Histogram", t2_ms);

    // ---------------------------------------------------------
    // Task 3: Sorting (std::sort on a copy so original order remains)
    // ---------------------------------------------------------
    auto t3_start = Clock::now();
    std::vector<double> sorted_data = data;
    std::sort(sorted_data.begin(), sorted_data.end());
    auto t3_end = Clock::now();
    double t3_ms = elapsed_ms(t3_start, t3_end);

    std::cout << "[Task 3] Sorting (" << t3_ms << " ms)\n"
              << "  First 3 : " << sorted_data[0] << ", " << sorted_data[1] << ", " << sorted_data[2] << "\n"
              << "  Last 3  : " << sorted_data[N-3] << ", " << sorted_data[N-2] << ", " << sorted_data[N-1] << "\n\n";
    log_csv(csv_file, N, "Sorting", t3_ms);

    // ---------------------------------------------------------
    // Task 4: Pearson Correlation (between data and data_col2)
    // ---------------------------------------------------------
    auto t4_start = Clock::now();
    double sum_x = 0.0, sum_y = 0.0;
    for (size_t i = 0; i < N; ++i) {
        sum_x += data[i];
        sum_y += data_col2[i];
    }
    double mean_x = sum_x / static_cast<double>(N);
    double mean_y = sum_y / static_cast<double>(N);

    double num = 0.0, den_x = 0.0, den_y = 0.0;
    for (size_t i = 0; i < N; ++i) {
        double dx = data[i] - mean_x;
        double dy = data_col2[i] - mean_y;
        num += dx * dy;
        den_x += dx * dx;
        den_y += dy * dy;
    }
    double pearson_r = num / std::sqrt(den_x * den_y);
    auto t4_end = Clock::now();
    double t4_ms = elapsed_ms(t4_start, t4_end);

    std::cout << "[Task 4] Pearson Correlation (" << t4_ms << " ms)\n"
              << "  r = " << std::setprecision(6) << pearson_r << "\n\n";
    log_csv(csv_file, N, "PearsonCorrelation", t4_ms);

    // ---------------------------------------------------------
    // Task 5: Moving Average (rolling window)
    // ---------------------------------------------------------
    auto t5_start = Clock::now();
    size_t out_size = (N >= window_size) ? (N - window_size + 1) : 0;
    std::vector<double> moving_avg(out_size);
    if (out_size > 0) {
        double window_sum = 0.0;
        for (size_t i = 0; i < window_size; ++i) {
            window_sum += data[i];
        }
        moving_avg[0] = window_sum / static_cast<double>(window_size);
        for (size_t i = window_size; i < N; ++i) {
            window_sum += data[i] - data[i - window_size];
            moving_avg[i - window_size + 1] = window_sum / static_cast<double>(window_size);
        }
    }
    auto t5_end = Clock::now();
    double t5_ms = elapsed_ms(t5_start, t5_end);

    std::cout << "[Task 5] Moving Average (" << std::setprecision(3) << t5_ms << " ms)\n"
              << "  Output length : " << out_size << "\n";
    if (out_size > 0) {
        std::cout << "  First value   : " << moving_avg.front() << "\n"
                  << "  Last value    : " << moving_avg.back() << "\n\n";
    }
    log_csv(csv_file, N, "MovingAverage", t5_ms);

    // ---------------------------------------------------------
    // Task 6: Outlier Detection (Z-score method, |Z| > 3)
    // ---------------------------------------------------------
    auto t6_start = Clock::now();
    size_t outlier_count = 0;
    if (std_dev > 0.0) {
        for (size_t i = 0; i < N; ++i) {
            double z = std::abs((data[i] - mean) / std_dev);
            if (z > 3.0) {
                outlier_count++;
            }
        }
    }
    auto t6_end = Clock::now();
    double t6_ms = elapsed_ms(t6_start, t6_end);

    std::cout << "[Task 6] Outlier Detection (" << t6_ms << " ms)\n"
              << "  Outliers (|Z| > 3) : " << outlier_count << "\n\n";
    log_csv(csv_file, N, "OutlierDetection", t6_ms);

    auto t_total_end = Clock::now();
    double total_ms = elapsed_ms(t_total_start, t_total_end);

    std::cout << "=== Total Analytics Time: " << total_ms << " ms ===\n";
    std::cout << "Timings appended to: " << csv_file << "\n";
    log_csv(csv_file, N, "Total", total_ms);

    return 0;
}
