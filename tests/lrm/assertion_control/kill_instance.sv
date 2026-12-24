// 20.11: Kill aborts the executing attempts of the specified instance only.
module sub(input logic clk, a, b);
  int failures;

  a1: assert property (@(posedge clk) a |=> b) else failures++;
endmodule

module top;
  bit clk, a, b;

  sub u1(clk, a, b);
  sub u2(clk, a, b);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
    $assertkill(0, top.u1);
    a = 0;
    #5 clk = 1;
    #5 $display("failures: u1 %0d, u2 %0d", u1.failures, u2.failures);
  end
endmodule
