// 12.4.2: another unique-if may be nested in the series inside begin-end. The
// explicit else means that the outer one, which has no match, is not violated.
module top;
  logic a = 0, b = 1;
  initial
    unique if (a) $display("a"); else begin unique if (b) $display("b"); end
endmodule
