// Disabling the outermost scope of a procedure clears that procedure's pending
// reports, observed (a1) and final (a3), not those of other processes (16.4.1, 16.4.4,
// 16.4.5). The #0 puts the disable after the assertions and before the Observed region.
module child;
  initial begin : p
    #5;
    a1: assert #0 (1'b0) else $display("a1 failed");
    a3: assert final (1'b0) else $display("a3 failed");
    #10;
  end

  initial begin : other
    #5;
    a2: assert #0 (1'b0) else $display("a2 failed");
    a4: assert final (1'b0) else $display("a4 failed");
    #10;
  end
endmodule

module top;
  child c();

  initial begin
    #5;
    #0 disable c.p;
    #1 $display("done");
  end
endmodule
