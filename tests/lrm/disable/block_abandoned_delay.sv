// The delay a disabled block was waiting on has no later effect. It would have expired
// at 50, during the second delay after the block, not the first (9.6.2).
module top;
  initial begin : p
    begin : blk
      #50 $display("blk finished");
    end
    $display("after blk at %0d", $time);
    #20 $display("second at %0d", $time);
    #100 $display("third at %0d", $time);
  end

  initial
    #5 disable p.blk;
endmodule
