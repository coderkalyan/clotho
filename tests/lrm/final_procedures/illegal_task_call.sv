// A task call is illegal even if the task has no time control.
module top;
  int n = 0;

  task set();
    n = 1;
  endtask

  initial #1 $finish;

  final begin
    set();
    $display("n=%0d", n);
  end
endmodule
