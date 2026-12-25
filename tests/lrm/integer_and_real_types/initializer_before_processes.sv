// 6.8, 10.5: static variables have their initial values before any initial or
// always procedure starts. Each module observes the other's variable, so that an
// initializer run as a process shows whichever module starts first.
module child;
  int v = 5;
  int seen, count;
  always @(top.v) count++;
  initial seen = top.v;
endmodule

module top;
  int v = 6;
  int seen, count;
  child u ();
  always @(u.v) count++;
  initial seen = u.v;
  initial begin
    #1;
    $display("top read %0d, child read %0d", seen, u.seen);
    $display("events of initialization %0d %0d", count, u.count);
    v = 16;
    u.v = 15;
    #1;
    $display("events of assignment %0d %0d", count, u.count);
  end
endmodule
