// 28.4: gates with more than two inputs extend the two-input tables. For an odd number of
// inputs the text leaves xnor open; by ruling it is the inverse of xor over all inputs.
module top;
  logic [3:0] i;
  wire o_and, o_nand, o_or, o_nor, o_xor, o_xnor3, o_xnor4;
  and  g1 (o_and, i[0], i[1], i[2]);
  nand g2 (o_nand, i[0], i[1], i[2]);
  or   g3 (o_or, i[0], i[1], i[2]);
  nor  g4 (o_nor, i[0], i[1], i[2]);
  xor  g5 (o_xor, i[0], i[1], i[2]);
  xnor g6 (o_xnor3, i[0], i[1], i[2]);
  xnor g7 (o_xnor4, i[0], i[1], i[2], i[3]);
  task show;
    #1 $display("%b : and3=%b nand3=%b or3=%b nor3=%b xor3=%b xnor3=%b xnor4=%b", i,
                o_and, o_nand, o_or, o_nor, o_xor, o_xnor3, o_xnor4);
  endtask
  initial begin
    i = 4'b0000; show;
    i = 4'b0001; show;
    i = 4'b0011; show;
    i = 4'b0100; show;
    i = 4'b0111; show;
    i = 4'b1111; show;
    i = 4'b0x01; show;
  end
endmodule
