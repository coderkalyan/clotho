// Blocks low and values contradict each other for every element.
class A;
  rand int v[3];
  constraint low { foreach (v[i]) v[i] < 0; }
  constraint values { foreach (v[i]) v[i] == i + 7; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.low.constraint_mode(0);
    ok = a.randomize();
    $display("ok=%0d v=%0d %0d %0d", ok, a.v[0], a.v[1], a.v[2]);
    $finish;
  end
endmodule
