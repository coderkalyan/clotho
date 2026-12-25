// 20.14.1, Annex N: uniform() can exceed its upper bound; $random then returns
// the largest integer. This seed steps to 32'hffffffff, where it does.
module top;
  int seed, r;
  initial begin
    seed = -1271221770;
    r = $random(seed);
    $display("%0d seed %0d", r, seed);
  end
endmodule
