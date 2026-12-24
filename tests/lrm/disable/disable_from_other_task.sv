// A task called by one process can disable a block of another. The task goes on after
// the disable, and the other process resumes once, after the block (9.6.2).
module top;
  task killer;
    #5 disable p.blk;
    #1 $display("killer continues at %0d", $time);
  endtask

  initial begin : p
    begin : blk
      #100 $display("blk finished");
    end
    $display("after blk at %0d", $time);
    #10 $display("p resumes at %0d", $time);
  end

  initial
    killer();
endmodule
