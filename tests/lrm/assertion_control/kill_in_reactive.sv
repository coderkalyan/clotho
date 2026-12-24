// 20.11, 16.4.1: Kill in the Reactive region does not stop an action already decided. Each of two
// actions kills every assertion, so whichever runs first, the other must still run.
module top;
  bit clk;
  bit v = 1;
  int concurrent_n, deferred_n;

  a1: assert property (@(posedge clk) v) begin
    concurrent_n++;
    $assertkill;
  end

  a2: assert property (@(posedge clk) v) begin
    concurrent_n++;
    $assertkill;
  end

  function void deferred_action;
    deferred_n++;
    $assertkill;
  endfunction

  initial begin
    #5 clk = 1;
    #5 $display("concurrent actions: %0d", concurrent_n);
    $asserton;
    a3: assert #0 (v) deferred_action();
    a4: assert #0 (v) deferred_action();
    #1 $display("deferred actions: %0d", deferred_n);
  end
endmodule
