// "older" exists when a.c is turned off and "newer" is created later. Both keep
// their own initial mode.
class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a, older, newer;
  int ok;
  initial begin
    a = new;
    older = new;
    a.c.constraint_mode(0);
    newer = new;
    $display("%0d %0d %0d", a.c.constraint_mode(), older.c.constraint_mode(),
             newer.c.constraint_mode());
    ok = older.randomize();
    $display("ok=%0d x=%0d", ok, older.x);
    $finish;
  end
endmodule
