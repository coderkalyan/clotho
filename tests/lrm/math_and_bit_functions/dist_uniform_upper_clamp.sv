// Annex N, rtl_dist_uniform(): uniform() can slightly exceed its upper bound;
// the result is then limited to end. This seed steps to 32'hffffffff, where it
// does.
module top;
  int seed, r;
  initial begin
    seed = -1271221770;
    r = $dist_uniform(seed, 0, 99);
    $display("%0d seed %0d", r, seed);
  end
endmodule
