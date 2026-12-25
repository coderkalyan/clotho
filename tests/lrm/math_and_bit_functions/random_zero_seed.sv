// Annex N, uniform(): a seed of 0 is replaced by 259341593 before the step,
// for $random and for the distribution functions alike.
module top;
  int seed, r;
  initial begin
    seed = 0;
    r = $random(seed);
    $display("random %0d seed %0d", r, seed);
    r = $random(seed);
    $display("random %0d seed %0d", r, seed);
    seed = 0;
    r = $dist_uniform(seed, 0, 999);
    $display("uniform %0d seed %0d", r, seed);
  end
endmodule
