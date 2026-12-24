// 9.7: a process that asks for its own status is RUNNING, also after it has waited.
// A.8.2: a method can be called on the result of status() directly.
module t;
  process p;
  process::state s;

  initial begin
    p = process::self();
    s = p.status();
    $display("before waiting: %s", s.name());
    #1 s = p.status();
    $display("after waiting: %s", s.name());
    $display("in one expression: %s", p.status().name());
  end
endmodule
