// 20.14.2, 4.9.7: writing back the seed is an update like that of a blocking
// assignment, so whatever waits for the variable sees it.
module top;
  int seed, r, seen;
  int follow;
  assign follow = seed;
  always @(seed) seen = seed;
  initial begin
    seed = 1;
    #1 r = $random(seed);
    #1 $display("assign %0d", follow);
    $display("always %0d", seen);
  end
endmodule
