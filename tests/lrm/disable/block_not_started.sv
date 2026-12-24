// Disabling a block that has not started has no effect, then or when it later runs
// (9.6.2, example 3).
module top;
  initial begin : p
    #10;
    begin : blk
      #10 $display("blk finished at %0d", $time);
    end
  end

  initial
    #5 disable p.blk;
endmodule
