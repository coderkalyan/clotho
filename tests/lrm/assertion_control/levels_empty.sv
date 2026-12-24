// 20.11, Syntax 20-12: levels may be left empty before a scope list and is then 0. The scope's parent
// is not affected.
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
  bit clk, ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  mid u_mid(clk);

  initial begin
    $assertcontrol(4, , , , top.u_mid);
    #5 clk = 1;
    #5 $display("top %0d, mid %0d, leaf %0d", ran, u_mid.ran, u_mid.u_leaf.ran);
  end
endmodule
