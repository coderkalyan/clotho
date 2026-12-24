// Annex N, rtl_dist_uniform(): when start is not below end, start is returned
// and the seed stays as it is.
module top;
  int seed, r;
  initial begin
    seed = 1;
    r = $dist_uniform(seed, 5, 5);
    $display("equal %0d seed %0d", r, seed);
    seed = 1;
    r = $dist_uniform(seed, 9, 3);
    $display("reversed %0d seed %0d", r, seed);
  end
endmodule
