// Disabling the outermost scope of a procedure flushes its pending deferred reports
// also when the procedure itself (p) or its child (q) does it (16.4.2, 16.4.4).
module top;
  initial begin : p
    #5;
    a1: assert #0 (1'b0) else $display("a1 failed");
    disable p;
  end

  initial begin : q
    #5;
    a2: assert #0 (1'b0) else $display("a2 failed");
    fork
      disable q;
    join
  end

  initial
    #6 $display("done");
endmodule
