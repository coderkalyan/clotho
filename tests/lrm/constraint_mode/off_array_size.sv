// While n is off the size of v is not constrained, so randomize() does not
// resize the array (18.4).
class A;
  rand int v[];
  constraint n { v.size() == 4; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.v = new[2];
    a.n.constraint_mode(0);
    ok = a.randomize();
    $display("off: ok=%0d size=%0d", ok, a.v.size());
    a.n.constraint_mode(1);
    ok = a.randomize();
    $display("on: ok=%0d size=%0d", ok, a.v.size());
    $finish;
  end
endmodule
