// 16.3 (Syntax 16-1): the operand is an expression, not the cond_predicate of an if, so &&& is illegal.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    assert (a &&& b) else $display("fail");
    $display("done");
  end
endmodule
