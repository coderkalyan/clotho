// 16.3: the pass statement runs on success, the fail statement on failure, and either may be omitted.
// 16.2: simulation checks an assume in the same way.
module top;
  logic a;
  initial begin
    for (int i = 0; i < 2; i++) begin
      a = (i == 1);
      $display("a=%0d", a);
      assert (a) $display("both: pass"); else $display("both: fail");
      assert (a) else $display("else only: fail");
      assume (a) $display("assume: pass"); else $display("assume: fail");
    end
    assert (a) $display("pass only: pass");
    assert (a);
    $display("done");
  end
endmodule
