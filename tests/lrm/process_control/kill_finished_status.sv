// 9.7: a process that terminated normally stays FINISHED when kill() is called on it.
module t;
  process p;
  process::state s;

  initial begin
    fork
      p = process::self();
    join
    #1 s = p.status();
    $display("before kill: %s", s.name());
    p.kill();
    s = p.status();
    $display("after kill: %s", s.name());
  end
endmodule
