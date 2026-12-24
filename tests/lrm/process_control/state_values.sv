// 9.7: the members of process::state, in the order the prototype declares them.
module t;
  process::state s;

  initial begin
    s = process::FINISHED;
    $display("%s = %0d", s.name(), s);
    s = process::RUNNING;
    $display("%s = %0d", s.name(), s);
    s = process::WAITING;
    $display("%s = %0d", s.name(), s);
    s = process::SUSPENDED;
    $display("%s = %0d", s.name(), s);
    s = process::KILLED;
    $display("%s = %0d", s.name(), s);
  end
endmodule
