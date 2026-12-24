// 16.3, 20.10: legal counterparts of the illegal designs, in the same surroundings.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    assert (a) else $display("miss");
    cover (a) $display("hit");
    assert (a && b) else $display("fail");
    if (!a) $fatal(1, "bad");
    if (!a) $fatal(2);
    if (!a) $fatal;
    $display("done");
  end
endmodule
