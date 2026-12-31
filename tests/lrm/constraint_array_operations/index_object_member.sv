// A random index selects a random object, and the constraint applies to the member of that object
// (18.5.8). The other objects are free. The index is limited to the array of handles (ruling): 0
// read for a missing object would differ from 7 and allow y == 3.
module t;
  class Item;
    rand bit [2:0] v;
  endclass

  class C;
    rand bit [1:0] y;
    rand Item h[3];
    constraint c { h[y].v != 7; }
  endclass

  C c;
  bit failed, selected, other;
  bit seen[4];

  initial begin
    c = new;
    foreach (c.h[j]) c.h[j] = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.y] = 1;
      for (int j = 0; j < 3; j++)
        if (c.h[j].v == 7) begin
          if (j == c.y) selected = 1;
          else other = 1;
        end
    end
    $display("failed: %0d", failed);
    $display("selected member is 7: %0d", selected);
    $display("another member is 7: %0d", other);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
