#pragma once

// Point in machine coordinates (mm). 
// All calculations following ImageProcessor are performed using double-precision 
// floating-point numbers (double).
struct Point {
    double x = 0.0;
    double y = 0.0;
};
