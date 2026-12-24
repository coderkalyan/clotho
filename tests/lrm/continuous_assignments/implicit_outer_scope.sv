// A target declared in an enclosing scope is that net, not a new implicit one.
module top;
  wire w;
  if (1) begin : g
    assign w = 1'b1;
  end
  initial #1 $display("w=%b", w);
endmodule
