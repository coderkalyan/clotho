// Disabling a block that is executing also ends a process forked by a task the block
// called, although that task has returned (9.6.2).
module top;
  task t;
    fork
      #10 $display("child finished");
    join_none
  endtask

  initial begin : p
    begin : blk
      t();
      #100 $display("blk finished");
    end
    $display("after blk at %0d", $time);
  end

  initial
    #5 disable p.blk;
endmodule
