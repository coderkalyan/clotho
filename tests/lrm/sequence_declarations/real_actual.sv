// 16.8, 16.8.1: a real actual is rounded for an int formal and stays real for an untyped one.
module top;
  bit clk;
  real r;
  int n;
  bit [1:3] int_hit, untyped_hit;

  sequence si(int x);
    x == 3;
  endsequence

  sequence su(x);
    x == 0.25;
  endsequence

  cover property (@(posedge clk) si(r)) int_hit[n] = 1;
  cover property (@(posedge clk) su(r)) untyped_hit[n] = 1;

  initial begin
    for (n = 1; n <= 3; n++) begin
      r = (n == 1) ? 2.5 : (n == 2) ? 0.25 : 3.0;
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("int formal:     %b", int_hit);
    $display("untyped formal: %b", untyped_hit);
  end
endmodule
