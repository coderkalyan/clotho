// A variable that a unique group reaches twice is one member of it (18.5.4; the ruling in
// docs/lrm/990.md): through an array and one of its elements, through two slices that
// overlap, and through an element that a foreach names beside its array.
module t;
  class C;
    rand bit [1:0] a[3];
    constraint u { unique {a, a[0]}; }
  endclass

  class Slices;
    rand bit [1:0] a[4];
    constraint u { unique {a[0:2], a[1:3]}; }
  endclass

  class Each;
    rand bit [1:0] a[3];
    constraint u { foreach (a[i]) unique {a, a[i]}; }
  endclass

  C c;
  Slices s;
  Each e;
  bit failed, wrong;

  initial begin
    c = new;
    s = new;
    e = new;
    repeat (200) begin
      if (c.randomize() != 1 || s.randomize() != 1 || e.randomize() != 1) failed = 1;
      if (c.a[0] == c.a[1] || c.a[0] == c.a[2] || c.a[1] == c.a[2]) wrong = 1;
      if (e.a[0] == e.a[1] || e.a[0] == e.a[2] || e.a[1] == e.a[2]) wrong = 1;
      for (int i = 0; i < 4; i++)
        for (int j = i + 1; j < 4; j++) if (s.a[i] == s.a[j]) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule
