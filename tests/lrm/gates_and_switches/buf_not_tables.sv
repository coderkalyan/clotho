// 28.5, Table 28-4: the last terminal is the input, every other terminal is an output,
// and a z input gives x.
module top;
  logic i;
  logic [3:0] v = 4'bzx10;
  wire b1, b2, b3, n1, n2;
  buf g1 (b1, b2, b3, i);
  not g2 (n1, n2, i);
  initial
    for (int k = 0; k < 4; k++) begin
      i = v[k];
      #1 $display("%b : buf=%b%b%b not=%b%b", i, b1, b2, b3, n1, n2);
    end
endmodule
