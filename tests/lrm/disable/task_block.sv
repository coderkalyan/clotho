// A block in a static task can be disabled from outside the task. It ends in both
// activations, and each goes on with the rest of the task (9.6.2, 9.6.3, 23.6).
module top;
  task t;
    begin : blk
      #10 $display("rest of blk");
    end
    #1 $display("t after blk at %0d", $time);
  endtask

  initial
    t();

  initial
    #2 t();

  initial
    #5 disable t.blk;
endmodule
