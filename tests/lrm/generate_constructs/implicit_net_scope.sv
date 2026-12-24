// 6.10: a net implied by a reference in a generate block belongs to that block alone.
module top;
  if (1) begin : a
    assign w = 1'b1;
  end
  if (1) begin : b
    assign w = 1'b0;
  end
  initial #1 $display("%b %b", a.w, b.w);
endmodule
