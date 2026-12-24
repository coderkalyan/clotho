// 16.8, 16.8.1: an actual wider than 64 bits keeps the bits that its formal has room for.
module top;
  bit clk;
  bit [127:0] v;
  int n;
  bit [1:3] untyped_hit, w128_hit, w64_hit;

  sequence su(x);
    x;
  endsequence

  sequence s128(bit [127:0] x);
    x;
  endsequence

  sequence s64(bit [63:0] x);
    x;
  endsequence

  cover property (@(posedge clk) su(v)) untyped_hit[n] = 1;
  cover property (@(posedge clk) s128(v)) w128_hit[n] = 1;
  cover property (@(posedge clk) s64(v)) w64_hit[n] = 1;

  initial begin
    for (n = 1; n <= 3; n++) begin
      v = 0;
      v[100] = (n == 2);
      v[3] = (n == 3);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("untyped formal: %b", untyped_hit);
    $display("128-bit formal: %b", w128_hit);
    $display("64-bit formal:  %b", w64_hit);
  end
endmodule
