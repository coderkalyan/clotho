// 20.11: Kill flushes only the reports of the specified assertions from a process's queue.
module top;
  bit v = 1;

  initial begin : main
    a1: assert #0 (v) $display("a1");
    a2: assert #0 (v) $display("a2");
    $assertkill(0, top.main.a1);
    #1 $display("done");
  end
endmodule
