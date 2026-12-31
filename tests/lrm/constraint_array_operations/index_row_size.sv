// $size(m[y]) and m[z].size() depend on the row that the random index selects (20.7, 7.5.2), so
// they limit the index. Before each call y and z select rows that do not meet the constraints.
module t;
  class C;
    rand bit [1:0] y, z;
    bit m[][];
    constraint query { $size(m[y]) == 2; }
    constraint method { m[z].size() < 2; }
  endclass

  C c;
  bit failed;
  bit seen_y[4], seen_z[4];

  initial begin
    c = new;
    c.m = new[4];
    c.m[0] = new[1];
    c.m[1] = new[2];
    // c.m[2] is empty.
    c.m[3] = new[2];
    repeat (200) begin
      c.y = 0;
      c.z = 1;
      if (c.randomize() != 1) failed = 1;
      seen_y[c.y] = 1;
      seen_z[c.z] = 1;
    end
    $display("failed: %0d", failed);
    $write("size 2:");
    foreach (seen_y[j]) if (seen_y[j]) $write(" %0d", j);
    $write("\nsize below 2:");
    foreach (seen_z[j]) if (seen_z[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
