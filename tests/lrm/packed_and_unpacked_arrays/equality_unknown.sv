module top;
  logic a [2] = '{1'bx, 1'b1};
  logic b [2] = '{1'b1, 1'b1};
  logic c [2] = '{1'bx, 1'b1};
  initial begin
    $display("== ambiguous %b %b", a == b, a != b);
    $display("=== different %b %b", a === b, a !== b);
    $display("=== same %b %b", a === c, a !== c);
    b[1] = 1'b0;
    $display("== different %b %b", a == b, a != b);
  end
endmodule
