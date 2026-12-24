// 13.4 b): a function shall not enable a task, even one without time control.
module top;
  int x;

  task t();
    x = 1;
  endtask

  function void f();
    t();
  endfunction

  initial $display("done");
endmodule
