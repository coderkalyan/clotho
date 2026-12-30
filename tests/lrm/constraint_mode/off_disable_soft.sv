// While block drop is off, its "disable soft" does not discard the soft
// constraint in block s.
class A;
  rand int x;
  constraint s { soft x == 3; }
  constraint drop { disable soft x; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.drop.constraint_mode(0);
    ok = a.randomize();
    $display("ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
