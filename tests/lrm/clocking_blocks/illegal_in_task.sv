// A clocking block cannot be declared in a task.
module top;
  bit clk = 0;

  task t;
    clocking cb @(posedge clk); endclocking
  endtask

  initial #10 clk = 1;
endmodule
