// 16.3, 20.10: $error is the default only when there is no else clause; "else ;" is one, so failing is silent.
module top;
  logic a = 0;
  initial begin
    assert (a) else ;
    $display("after assert");
    assert (a) $display("pass"); else ;
    $display("after assert with pass statement");
    assume (a) else ;
    $display("after assume");
  end
endmodule
