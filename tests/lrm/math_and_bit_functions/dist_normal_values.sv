// 20.14.2, Annex N: $dist_normal(seed, mean, standard_deviation), rounded to
// the nearest integer on both sides of zero. The first call rejects one pair.
module top;
  int seed;
  longint r;
  initial begin
    seed = 1;
    r = $dist_normal(seed, 0, 1000);
    $display("%0d seed %0d", r, seed);
    r = $dist_normal(seed, 0, 1000);
    $display("%0d seed %0d", r, seed);
    seed = 1;
    r = $dist_normal(seed, -1000, 100);
    $display("mean -1000 %0d", r);
  end
endmodule
