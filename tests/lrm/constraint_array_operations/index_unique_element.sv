// unique {a[y], x} is a group of two members: x and the element that y selects (18.5.4). The
// other elements can equal x. y is solved together with them and is limited to the array (ruling).
module t;
  class C;
    rand bit [1:0] y, x;
    rand bit [1:0] a[3];
    constraint u { unique {a[y], x}; }
  endclass

  C c;
  bit failed, equal, other_equal;
  bit seen[4];

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.y] = 1;
      for (int j = 0; j < 3; j++)
        if (c.a[j] == c.x) begin
          if (j == c.y) equal = 1;
          else other_equal = 1;
        end
    end
    $display("failed: %0d", failed);
    $display("x equals the selected element: %0d", equal);
    $display("x equals another element: %0d", other_equal);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
