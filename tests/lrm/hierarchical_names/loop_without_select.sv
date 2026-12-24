// 23.6: a loop generate block is an array, even when the loop runs once.
module top;
  for (genvar i = 0; i < 1; i++) begin : g
    int v = 1;
  end

  initial begin
    #1;
    $display("%0d", g.v);
  end
endmodule
