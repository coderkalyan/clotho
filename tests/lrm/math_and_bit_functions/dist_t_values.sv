// 20.14.2, Annex N: $dist_t(seed, degree_of_freedom) draws the chi-square value
// before the normal value.
module top;
  int seed, r;
  initial begin
    seed = 772999773;
    r = $dist_t(seed, 2);
    $display("degree 2 %0d seed %0d", r, seed);
    seed = 1;
    r = $dist_t(seed, 1);
    $display("degree 1 %0d seed %0d", r, seed);
  end
endmodule
