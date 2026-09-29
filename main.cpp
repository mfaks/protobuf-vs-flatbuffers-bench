#include "src/telemetry_generator.h"
#include <iostream>

int main() {
    const auto batch = telemetry::generate_batch(1, 1);

    std::cout << "Metrics: " << batch.metrics.size() << ", logs: " << batch.logs.size() << '\n';

    return 0;
}