// A disable in the action block of a concurrent assertion, which runs in the Reactive
// region, disables a block of a design process (9.6.2, 4.4.2.6).
module top;
  bit clk;

  assert property (@(posedge clk) 1'b0) else disable p.blk;

  initial begin : p
    begin : blk
      #100 $display("blk finished");
    end
    $display("after blk at %0d", $time);
  end

  initial
    #5 clk = 1;
endmodule
