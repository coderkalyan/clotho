// A block that disables itself also ends the processes it forked. The child cannot
// have started, since the parent has not blocked yet (9.6.2, 9.3.2).
module top;
  initial begin
    begin : blk
      fork
        $display("child ran");
      join_none
      disable blk;
    end
    $display("after blk");
    #1 $display("done");
  end
endmodule
