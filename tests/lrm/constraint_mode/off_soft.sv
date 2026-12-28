// The later soft constraint has the higher priority (18.5.13.1), so x is 2 while
// both blocks are on. With high off, only the soft constraint in low is left.
class A;
  rand int x;
  constraint low { soft x == 1; }
  constraint high { soft x == 2; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    ok = a.randomize();
    $display("on: ok=%0d x=%0d", ok, a.x);
    a.high.constraint_mode(0);
    ok = a.randomize();
    $display("off: ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
