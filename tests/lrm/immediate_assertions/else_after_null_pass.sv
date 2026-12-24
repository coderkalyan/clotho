// 16.3 (Syntax 16-1): before an else the pass statement may be omitted but may not be a null statement.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    assert (a) ; else $display("miss");
    $display("done");
  end
endmodule
