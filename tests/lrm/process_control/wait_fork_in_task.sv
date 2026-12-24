// 9.6.1: wait fork waits for the children of every earlier fork of the process,
// whichever subroutine spawned them. In each case the child named is the last to end.
module t;
  function void spawn_in_function();
    fork
      #10;
    join_none
  endfunction

  task spawn_and_wait();
    fork
      #10;
    join_none
    wait fork;
  endtask

  initial begin
    fork
      #5;
      #30;
    join_any
    spawn_and_wait();
    $display("child left by the caller's join_any: returned at %0d", $time);
    spawn_in_function();
    wait fork;
    $display("child of a function: returned at %0d", $time);
  end
endmodule
