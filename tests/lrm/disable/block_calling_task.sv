// Disabling a block exits a task the block is executing. The name starts at the
// module that contains the disable statement (9.6.2, example 3).
module top;
  task t;
    #10 $display("t finished");
  endtask

  initial begin : p
    begin : blk
      t();
      $display("blk after t");
    end
    $display("after blk at %0d", $time);
  end

  initial
    #5 disable top.p.blk;
endmodule
