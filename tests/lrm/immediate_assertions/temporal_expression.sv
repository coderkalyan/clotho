// 16.3: the expression of an immediate assertion is nontemporal, so it cannot be a sequence.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    assert (a ##1 b) else $display("fail");
    $display("done");
  end
endmodule
