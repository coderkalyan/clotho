// Annex N, exponential(): where uniform() slightly exceeds 1 the result is
// negative, and rtl_dist_exponential() rounds it without limiting it to 0.
module top;
  int seed, r;
  initial begin
    seed = -1271221770;
    r = $dist_exponential(seed, 100000000);
    $display("%0d seed %0d", r, seed);
  end
endmodule
