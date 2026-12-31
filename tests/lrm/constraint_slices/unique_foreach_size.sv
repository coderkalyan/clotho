// In a foreach over d, d.size() is state with the size that the call chooses (18.5.7.1), so it can
// be a bound of a slice of another array. The slice is written twice the same way, and its
// elements are members of the group once (18.5.4, ruling). Without iterations x is free. With
// four elements the group has the value 3 twice, and every call returns 0 (18.6.3).
module t;
  class C;
    rand bit [2:0] x;
    rand bit d[];
    bit [2:0] q[$] = {1, 3, 5, 3};
    int count;
    constraint size { d.size() == count; }
    constraint c { foreach (d[i]) unique {x, q[0:d.size()-1], q[0:d.size()-1]}; }
  endclass

  C c;

  task automatic show(int count);
    int succeeded;
    bit seen[8];
    c.count = count;
    repeat (500)
      if (c.randomize() == 1) begin
        succeeded++;
        seen[c.x] = 1;
      end
    $write("count %0d succeeded %0d of 500:", count, succeeded);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    for (int count = 0; count <= 4; count++) show(count);
  end
endmodule
