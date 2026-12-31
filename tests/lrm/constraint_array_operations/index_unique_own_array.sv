// a[y] is already a member of the unique group through a, and a variable reached twice is one
// member (ruling on 18.5.4). The group is the 4 elements of a, whatever y is.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] a[4];
    constraint u { unique {a, a[y]}; }
  endclass

  C c;
  bit failed, repeated;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 4; i++)
        for (int j = 0; j < i; j++) if (c.a[i] == c.a[j]) repeated = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value: %0d", repeated);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
