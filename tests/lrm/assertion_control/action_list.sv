// 20.11: the action control tasks take levels and a list of scopes or assertions.
module sub(input logic clk);
  int passes;

  a1: assert property (@(posedge clk) 1'b1) passes++;
endmodule

module top;
  bit clk, v;
  int a1_n, a2_n;

  a1: assert property (@(posedge clk) v) else a1_n++;
  a2: assert property (@(posedge clk) v) else a2_n++;

  sub u1(clk);
  sub u2(clk);

  initial begin
    $assertpassoff(0, top.u1);
    $assertfailoff(0, top.a1);
    #5 clk = 1;
    #5;
    $display("pass off in u1: u1 %0d, u2 %0d", u1.passes, u2.passes);
    $display("fail off for a1: a1 %0d, a2 %0d", a1_n, a2_n);
  end
endmodule
