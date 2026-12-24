// 16.3, 9.3.5: the named block a label creates holds the action too, so disabling it ends the action.
module top;
  logic ok = 0;
  initial begin
    a1: assert (ok) else begin
      $display("a1 failed");
      disable a1;
      $display("a1 not disabled");
    end
    $display("after a1");
    a2: assert (!ok) #10 $display("a2 not disabled");
    $display("after a2 at %0d", $time);
  end
  initial #5 disable a2;
endmodule
