// In a state array, unique {m[y]} excludes the values of y whose row repeats a value. Rows with one
// element or none have fewer than two members, so the constraint has no effect for them (18.5.4).
module t;
  class C;
    rand bit [1:0] y;
    bit [3:0] m[][$];
    constraint u { unique {m[y]}; }
  endclass

  C c;
  bit failed;
  bit seen[4];

  initial begin
    c = new;
    c.m = new[4];
    c.m[0] = '{1, 2, 1};
    c.m[1] = '{3};
    // c.m[2] is empty.
    c.m[3] = '{4, 5};
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
