// %m in a fork inside a task or function includes both names. A task called
// from a fork child prints its own scope, not the fork.
module top;
  task tsk;
    fork : TF
      $display("in task %m");
    join
  endtask
  function automatic void fn();
    fork : FF
      $display("in function %m");
    join_none
  endfunction
  task tk;
    $display("called %m");
  endtask
  initial begin
    tsk();
    fn();
    #1;
    fork : CALL
      tk();
    join
  end
endmodule
