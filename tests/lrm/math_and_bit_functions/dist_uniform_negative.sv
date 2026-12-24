// 20.14.2, Annex N, rtl_dist_uniform(): both bounds are included. A negative r
// becomes (long)(r-1): rounded down, and one less than r when r is a whole
// number. The last seed steps to 2, where uniform() gives exactly -8388607.
module top;
  int seed, r;
  byte low, high;
  initial begin
    seed = 1;
    repeat (4) begin
      r = $dist_uniform(seed, -50, 49);
      $display("%0d", r);
    end
    $display("seed %0d", seed);
    low = -50;
    high = 49;
    seed = 69070;
    r = $dist_uniform(seed, low, high);
    $display("byte bounds %0d", r);
    seed = -1511872763;
    r = $dist_uniform(seed, -8388608, -1);
    $display("whole number %0d seed %0d", r, seed);
  end
endmodule
