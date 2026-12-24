// 20.7: $dimensions of a real variable is a constant expression, since real is a
// fixed-size type, and its value is 0.
module top;
  real r;
  if ($dimensions(r) == 0) begin : g
    initial $display("no dimensions");
  end
  else begin : g
    initial $display("some dimensions");
  end
endmodule
