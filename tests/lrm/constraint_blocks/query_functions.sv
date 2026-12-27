// The bit-vector system functions over random variables (20.9). For a 4-bit v, $countones(v) == 2
// holds for the values with two ones: 3, 5, 6, 9, 10, 12. For a 4-bit o, $onehot(o) holds for the
// values with exactly one bit set: 1, 2, 4, 8. For a 3-bit z, $onehot0(z) holds for the values with
// at most one bit set: 0, 1, 2, 4.
module t;
  class A;
    rand bit [3:0] v;
    constraint c { $countones(v) == 2; }
  endclass

  class B;
    rand bit [3:0] o;
    constraint c { $onehot(o); }
  endclass

  class Z;
    rand bit [2:0] z;
    constraint c { $onehot0(z); }
  endclass

  A a;
  B b;
  Z z;
  bit failed;
  bit sa[16], sb[16], sz[16];

  initial begin
    a = new; b = new; z = new;
    repeat (300) begin
      if (a.randomize() != 1 || $countones(a.v) != 2) failed = 1;
      if (b.randomize() != 1 || !$onehot(b.o)) failed = 1;
      if (z.randomize() != 1 || !$onehot0(z.z)) failed = 1;
      sa[a.v] = 1; sb[b.o] = 1; sz[z.z] = 1;
    end
    $display("failed: %0d", failed);
    $write("A:"); foreach (sa[i]) if (sa[i]) $write(" %0d", i); $write("\n");
    $write("B:"); foreach (sb[i]) if (sb[i]) $write(" %0d", i); $write("\n");
    $write("Z:"); foreach (sz[i]) if (sz[i]) $write(" %0d", i); $write("\n");
  end
endmodule
