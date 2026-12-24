// 16.3 (Syntax 16-1): an immediate cover has a pass statement only, no else clause.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    cover (a) $display("hit"); else $display("miss");
    $display("done");
  end
endmodule
