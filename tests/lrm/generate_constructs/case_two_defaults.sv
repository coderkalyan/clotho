// 12.5: a case-generate, like a case statement, cannot have two defaults, even if neither is selected.
module top;
  case (1) 1: begin : u end default: begin : u end default: begin : u end endcase
endmodule
