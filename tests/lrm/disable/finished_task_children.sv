// Disabling a task that has already returned ends the processes forked in it that
// still run; the caller is not disturbed (9.6.2, 9.6.3).
module top;
  task t;
    fork
      #10 $display("child finished");
    join_none
  endtask

  initial begin
    t();
    $display("after t at %0d", $time);
    #20 $display("caller continues at %0d", $time);
  end

  initial
    #5 disable t;
endmodule
