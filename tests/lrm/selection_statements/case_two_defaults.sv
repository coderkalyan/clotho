// 12.5: a case statement may not have more than one default.
module top;
  logic [1:0] a = 2;
  initial
    case (a) default: $display("one"); default: $display("other"); endcase
endmodule
