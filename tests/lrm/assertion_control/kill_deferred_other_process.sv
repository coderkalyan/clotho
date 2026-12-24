// 20.11: Kill flushes pending deferred reports of every process, not only of the calling one.
module top;
  bit v = 1;
  event kill_now;

  initial begin
    #1;
    a1: assert #0 (v) $display("pass");
    -> kill_now;
  end

  initial begin
    @(kill_now);
    $assertkill;
    #1 $display("done");
  end
endmodule
