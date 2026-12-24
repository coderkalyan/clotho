// A task whose last statement disables the block it was called from does not return
// into that block. The caller resumes once, after the block. p has not waited yet and
// calls a static task; q has just resumed from a delay and calls an automatic one
// (9.6.2).
module top;
  task t_static;
    disable p.blk;
  endtask

  task automatic t_auto;
    disable q.blk;
  endtask

  initial begin : p
    begin : blk
      t_static();
      $display("rest of p.blk");
    end
    $display("after p.blk at %0d", $time);
    #5 $display("p resumes at %0d", $time);
  end

  initial begin : q
    #1;
    begin : blk
      t_auto();
      $display("rest of q.blk");
    end
    $display("after q.blk at %0d", $time);
    #20 $display("q resumes at %0d", $time);
  end
endmodule
