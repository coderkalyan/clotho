// 9.6.1: a process spawned by a function is a child of the process that called the
// function, whose wait fork waits for it.
module top;
  function void f();
    fork
      #5;
    join_none
  endfunction

  initial begin
    f();
    wait fork;
    $display("%0d", $time);
  end
endmodule
