// The last iteration of block rising would read v[3], which does not exist. The
// block is off, so randomize() does not consider it.
class A;
  rand int v[3];
  constraint rising { foreach (v[i]) v[i + 1] > v[i]; }
  constraint values { foreach (v[i]) v[i] == i + 7; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.rising.constraint_mode(0);
    ok = a.randomize();
    $display("ok=%0d v=%0d %0d %0d", ok, a.v[0], a.v[1], a.v[2]);
    $finish;
  end
endmodule
