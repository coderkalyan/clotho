// A unique group and other constraints on its members hold together, and a solution is found
// if there is one (18.3). Eight different 3-bit values in ascending order are 0 to 7.
module t;
  class C;
    rand bit [2:0] a[8];
    constraint u { unique {a}; }
    constraint sorted { foreach (a[i]) if (i < 7) a[i] <= a[i + 1]; }
  endclass

  C c;

  initial begin
    c = new;
    $display("returned %0d", c.randomize());
    $write("a:");
    foreach (c.a[i]) $write(" %0d", c.a[i]);
    $write("\n");
  end
endmodule
