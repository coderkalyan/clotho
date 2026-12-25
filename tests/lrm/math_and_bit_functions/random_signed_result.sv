// 20.14.1: $random returns a signed 32-bit number, so % keeps its sign and a
// concatenation removes it.
module top;
  int seed, r;
  longint wide;
  initial begin
    seed = 1;
    r = $random(seed) % 60;
    $display("remainder %0d", r);
    seed = 1;
    r = {$random(seed)} % 60;
    $display("concatenated remainder %0d", r);
    seed = 1;
    wide = $random(seed);
    $display("widened %0d", wide);
  end
endmodule
