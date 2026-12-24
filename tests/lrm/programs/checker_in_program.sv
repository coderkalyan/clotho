// 24.3 (Syntax 24-1, concurrent_assertion_item), 3.11: a program may instantiate
// a checker, although it may not instantiate other design elements.
checker chk(logic clk, logic a);
  assert property (@(posedge clk) a) $display("checker pass");
endchecker

module top;
  logic clk = 0, a = 1;
  p u();
  initial #5 clk = 1;
endmodule

program p;
  chk c1(top.clk, top.a);
  initial #10;
endprogram
