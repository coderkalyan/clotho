// 11.4.13: both bounds of a range belong to it.
module top;
  int a;
  task check(int v);
    a = v;
    $display("%0d %b", a, a inside {[16:23], [32:47]});
  endtask
  initial begin
    check(15);
    check(16);
    check(23);
    check(24);
    check(32);
    check(47);
    check(48);
  end
endmodule
