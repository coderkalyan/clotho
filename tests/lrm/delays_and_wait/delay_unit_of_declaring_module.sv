// 3.14, 3.14.1: a delay in a task has the time unit and precision of the module that
// declares the task, not of its caller: 1.26 units of 10ns, rounded to 13ns.
`timescale 10ns/1ns
module slow;
  task t;
    #1.26;
  endtask
endmodule

`timescale 1ns/100ps
module top;
  slow s ();
  initial begin
    s.t();
    $display("%.1f", $realtime);
  end
endmodule
