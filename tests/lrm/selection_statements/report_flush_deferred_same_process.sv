// 12.4.2.1 with 16.4.2: a process has a pending violation report and a pending
// deferred assertion report. When it executes again in the same time step, both
// are discarded.
module top;
  logic a = 0, b = 0;

  always @(a or b) begin
    unique0 if (a) ;
    else if (b) ;
    assert #0 (a ^ b) else $display("assertion failure reported");
  end

  initial begin
    #1 a = 1;
    #1 b = 1;    // overlap, and the assertion fails
    #0 a = 0;    // only b, and the assertion passes
    #1 $display("done");
  end
endmodule
