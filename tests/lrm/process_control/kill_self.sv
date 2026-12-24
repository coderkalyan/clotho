// 9.7: an initial procedure that calls kill() on itself in its own body has terminated
// before kill() could return, so it executes nothing more.
module t;
  process p;
  process::state s;

  initial begin
    p = process::self();
    $display("before kill");
    p.kill();
    $display("after kill");
  end

  initial begin
    #1 s = p.status();
    $display("%s", s.name());
  end
endmodule
