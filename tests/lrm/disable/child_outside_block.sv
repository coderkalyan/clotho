// Only activity within the block ends: a child the process forked before entering
// the block goes on (9.6.2, 9.6.3).
module top;
  initial begin : p
    fork
      #10 $display("child finished at %0d", $time);
    join_none
    begin : blk
      #100 $display("blk finished");
    end
    $display("after blk at %0d", $time);
  end

  initial
    #5 disable p.blk;
endmodule
