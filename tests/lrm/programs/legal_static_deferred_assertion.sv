// 24.3 (Syntax 24-1), 16.4.3: a deferred assertion outside procedural code, which
// is not a program item, is legal in a module.
module top;
  logic a = 0;
  assert #0 (a !== 1'bx) $display("assertion passed");
endmodule
