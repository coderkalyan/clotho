// 12.5, Syntax 12-3: without inside, an item is an expression, not a range.
module top;
  logic [3:0] v = 8;
  initial
    case (v) [7:9]: $display("in"); default: $display("out"); endcase
endmodule
