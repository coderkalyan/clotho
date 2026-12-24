// 20.11: naming an assertion two instances down affects it in that instance only.
module leaf(input logic clk);
  bit ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;
endmodule

module mid(input logic clk);
  bit ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  leaf u_leaf(clk);
endmodule

module top;
  bit clk;

  mid m1(clk);
  mid m2(clk);

  initial begin
    $assertoff(0, top.m1.u_leaf.a1);
    #5 clk = 1;
    #5;
    $display("m1: mid %0d, leaf %0d", m1.ran, m1.u_leaf.ran);
    $display("m2: mid %0d, leaf %0d", m2.ran, m2.u_leaf.ran);
  end
endmodule
