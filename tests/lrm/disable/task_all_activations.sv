// Disabling a task that several processes have enabled disables every activation and
// ends the processes each has forked; each caller resumes after its own enable (9.6.2).
module top;
  task t;
    fork
      #10 $display("child finished");
    join_none
    #100 $display("t finished");
  endtask

  initial begin
    t();
    #1 $display("caller 1 at %0d", $time);
  end

  initial begin
    t();
    #2 $display("caller 2 at %0d", $time);
  end

  initial
    #5 disable t;
endmodule
