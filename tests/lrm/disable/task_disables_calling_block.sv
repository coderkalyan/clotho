// A task can disable the block it was called from: neither the task nor the block
// continues, and the process resumes once, after the block (9.6.2).
module top;
  task t;
    $display("in t");
    disable p.blk;
    $display("rest of t");
  endtask

  initial begin : p
    begin : blk
      t();
      $display("blk after t");
    end
    $display("after blk");
    #10 $display("still running at %0d", $time);
  end
endmodule
