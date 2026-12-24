// 20.14.1, 20.14.2, 13.5: the seed is copied in and out as if through a signed
// 32-bit 2-state integer; unknown bits of any argument count as 0.
module top;
  bit [63:0] wide;
  byte narrow;
  integer unknown;
  logic [7:0] low;
  int seed, r;
  initial begin
    wide = 64'h0000000100000005;
    r = $random(wide);
    $display("64-bit %0d seed %0d", r, wide);
    narrow = 1;
    r = $random(narrow);
    $display("byte 1 %0d seed %0d", r, narrow);
    narrow = -1;
    r = $random(narrow);
    $display("byte -1 %0d seed %0d", r, narrow);
    unknown = 'x;
    r = $random(unknown);
    $display("x %0d seed %0d", r, unknown);
    seed = 69070;
    low = 'x;
    r = $dist_uniform(seed, low, 99);
    $display("x start %0d seed %0d", r, seed);
  end
endmodule
