// Disabling the outermost scope of a procedure clears that procedure's pending
// concurrent assertion instances, not those of other processes (16.14.6.4). The #0
// puts the disable after the assertions and before the Observed region.
module top;
  bit clk;

  initial begin : p
    #5;
    a1: assert property (@(posedge clk) 1'b0) else $display("a1 failed");
    #10;
  end

  initial begin : other
    #5;
    a2: assert property (@(posedge clk) 1'b0) else $display("a2 failed");
    #10;
  end

  initial begin
    #5;
    #0 disable p;
    #10 $display("done");
  end

  initial
    #10 clk = 1;
endmodule
