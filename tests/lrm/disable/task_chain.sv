// Disabling a task in a chain of enables disables the tasks below it and resumes in
// the task above, after the enable (9.6.2).
module top;
  task t3;
    #10 $display("t3 finished");
  endtask

  task t2;
    t3();
    $display("t2 after t3");
  endtask

  task t1;
    t2();
    $display("t1 after t2 at %0d", $time);
  endtask

  initial begin
    t1();
    $display("after t1");
  end

  initial
    #5 disable t2;
endmodule
