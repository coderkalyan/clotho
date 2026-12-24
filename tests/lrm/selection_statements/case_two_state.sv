// 12.5: an x item does not match a 2-state 0; the item is not converted to the
// type of the case expression.
module top;
  bit   v = 0;
  logic u = 1'bx;

  initial begin
    case (v)
      u: $display("x item");
      0: $display("zero item");
    endcase
  end
endmodule
