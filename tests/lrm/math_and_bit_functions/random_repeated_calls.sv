// 20.14.1, 13.4.1: each call steps the seed, also when an identical call stands
// in the same expression or the result is discarded. The exclusive or does
// not depend on which call is evaluated first.
module top;
  int seed, r;
  initial begin
    seed = 1;
    r = $random(seed) ^ $random(seed);
    $display("two calls %h seed %0d", r, seed);
    seed = 1;
    void'($random(seed));
    $display("discarded seed %0d", seed);
  end
endmodule
