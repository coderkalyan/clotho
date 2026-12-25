// Syntax 27-1: a loop generate steps its genvar with any assignment operator, or with ++ or --.
module top;
  for (genvar g = 1; g < 10; g += 4) begin : up
    initial #(g) $display("up %0d", g);
  end
  for (genvar g = 8; g > 1; g >>= 1) begin : halve
    initial #(20 + g) $display("halve %0d", g);
  end
  for (genvar g = 3; g > 0; --g) begin : down
    initial #(40 + g) $display("down %0d", g);
  end
endmodule
