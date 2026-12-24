// 24.5: a module shall not call a program's task.
module top;
  initial #1 u.show();
  p u();
endmodule

program p;
  task show();
    $display("show");
  endtask
  initial #2;
endprogram
