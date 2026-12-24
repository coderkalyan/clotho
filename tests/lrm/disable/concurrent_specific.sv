// Disabling a procedural concurrent assertion clears its pending instances and no
// others (16.14.6.4).
module top;
  bit clk;

  initial begin : p
    #5;
    a1: assert property (@(posedge clk) 1'b0) else $display("a1 failed");
    a2: assert property (@(posedge clk) 1'b0) else $display("a2 failed");
    disable a1;
    #10 $display("done");
  end

  initial
    #10 clk = 1;
endmodule
