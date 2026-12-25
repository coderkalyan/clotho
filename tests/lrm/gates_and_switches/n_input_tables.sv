// Table 28-3: a z input counts as x, and a controlling input decides the output alone.
module top;
  logic a, b;
  logic [3:0] v = 4'bzx10;
  wire o_and, o_nand, o_or, o_nor, o_xor, o_xnor;
  and  g1 (o_and, a, b);
  nand g2 (o_nand, a, b);
  or   g3 (o_or, a, b);
  nor  g4 (o_nor, a, b);
  xor  g5 (o_xor, a, b);
  xnor g6 (o_xnor, a, b);
  initial begin
    $display("a b : and nand or nor xor xnor");
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 4; j++) begin
        a = v[i];
        b = v[j];
        #1 $display("%b %b : %b %b %b %b %b %b", a, b,
                    o_and, o_nand, o_or, o_nor, o_xor, o_xnor);
      end
  end
endmodule
