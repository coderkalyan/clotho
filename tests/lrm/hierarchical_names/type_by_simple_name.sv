// 6.18: a type name of the enclosing module is visible in its generate blocks.
module top;
  typedef logic [4:0] word_t;

  if (1) begin : g
    word_t w;
  end

  initial begin
    #1;
    $display("%0d", $bits(g.w));
  end
endmodule
