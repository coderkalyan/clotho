// Disabling a sequential block that its process has already left ends the processes
// forked in it that still run; the process that left it is not disturbed (9.6.2, 9.6.3).
module top;
  initial begin : p
    begin : blk
      fork
        #10 $display("child finished");
      join_none
    end
    $display("after blk at %0d", $time);
    #20 $display("p continues at %0d", $time);
  end

  initial
    #5 disable p.blk;
endmodule
