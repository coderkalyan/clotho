// Disabling a block ends the processes forked by a task the block is executing
// (9.6.2).
module top;
  task t;
    fork
      #10 $display("child 1 finished");
      #20 $display("child 2 finished");
    join
    $display("t finished");
  endtask

  initial begin : p
    begin : blk
      t();
    end
    $display("after blk at %0d", $time);
  end

  initial
    #5 disable p.blk;
endmodule
