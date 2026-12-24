// 23.9: a task cannot have the name of a variable of the same module.
module top;
  int x;
  task x; endtask

  initial begin
    #1;
    $display("done");
  end
endmodule
