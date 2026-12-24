// The event control a disabled block was waiting on is terminated with it: e1 does
// not end the wait for e2 that follows the block (9.6.2).
module top;
  event e1, e2;

  initial begin : p
    begin : blk
      @e1;
    end
    @e2 $display("next wait ends at %0d", $time);
  end

  initial begin
    #5 disable p.blk;
    #5 ->e1;
    #5 ->e2;
  end
endmodule
