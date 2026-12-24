// 28.4: one input is legal, but no table shows the result. By ruling, and, or and xor act as
// buf does, and nand, nor and xnor act as not does, so a z input gives x.
module top;
  logic a;
  wire o_and, o_nand, o_or, o_nor, o_xor, o_xnor;
  and  g1 (o_and, a);
  nand g2 (o_nand, a);
  or   g3 (o_or, a);
  nor  g4 (o_nor, a);
  xor  g5 (o_xor, a);
  xnor g6 (o_xnor, a);
  task show;
    #1 $display("%b : and=%b nand=%b or=%b nor=%b xor=%b xnor=%b", a,
                o_and, o_nand, o_or, o_nor, o_xor, o_xnor);
  endtask
  initial begin
    a = 1'b0; show;
    a = 1'b1; show;
    a = 1'bz; show;
  end
endmodule
