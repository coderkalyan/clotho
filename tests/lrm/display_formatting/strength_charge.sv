// A trireg net that has lost its driver prints the mnemonic of its charge
// strength with the value it holds.
module top;
  logic en = 1'b1;
  logic one = 1'b1;
  logic nil = 1'b0;
  trireg (large) a;
  trireg         b;
  trireg (small) c;
  bufif1 g1 (a, one, en);
  bufif1 g2 (b, nil, en);
  bufif1 g3 (c, one, en);
  initial begin
    #1 $display("%v %v %v", a, b, c);
    en = 1'b0;
    #1 $display("%v %v %v", a, b, c);
  end
endmodule
