// Disabling a block that is not the outermost scope of the procedure does not flush
// pending concurrent assertion instances (16.14.6.4).
module top;
  bit clk;

  initial begin : p
    #5;
    begin : inner
      a1: assert property (@(posedge clk) 1'b0) else $display("a1 failed");
      disable inner;
      $display("rest of inner");
    end
    #10 $display("done");
  end

  initial
    #10 clk = 1;
endmodule
