// 9.5, 9.7: the same initial procedure in two instances is two processes.
module sub;
  process p;
  bit went_on = 0;

  initial begin
    p = process::self();
    #5 went_on = 1;
  end
endmodule

module t;
  sub u1();
  sub u2();
  process::state s;

  initial begin
    #1;
    $display("same process: %0d", u1.p == u2.p);
    u1.p.kill();
    s = u1.p.status();
    $display("u1: %s", s.name());
    #10;
    $display("u1 went on: %0d", u1.went_on);
    $display("u2 went on: %0d", u2.went_on);
  end
endmodule
