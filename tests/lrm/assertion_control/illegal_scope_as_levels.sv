// 20.11: the first argument of $assertoff is levels, an integer expression; an instance is not one.
module sub(input logic clk);
  int a1_n, a2_n;

  a1: assert property (@(posedge clk) 1'b1) a1_n++;
  a2: assert property (@(posedge clk) 1'b1) a2_n++;
endmodule

module top;
  bit clk;

  sub u1(clk);
  sub u2(clk);

  initial begin
    $assertoff(top.u1, top.u2.a1);
    #5 clk = 1;
    #5;
    $display("u1: a1 %0d, a2 %0d", u1.a1_n, u1.a2_n);
    $display("u2: a1 %0d, a2 %0d", u2.a1_n, u2.a2_n);
  end
endmodule
