// Disabling a block that its process has already left has no effect, whether that
// process or another one does it (9.6.2, example 3).
module top;
  initial begin : p
    begin : blk
      #10;
    end
    $display("after blk at %0d", $time);
    disable blk;
    #10 $display("still running at %0d", $time);
  end

  initial
    #15 disable p.blk;
endmodule
