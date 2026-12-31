// A part-select after a random index selects bits of the chosen element (11.5.2). It works on a
// state array, where it limits the index, and on a random array. There the other bits of the
// element and all bits of the other elements stay free.
module t;
  class C;
    rand bit [1:0] y, z;
    bit [7:0] s[4] = '{8'h1A, 8'hA1, 8'hFA, 8'h0B};
    rand bit [7:0] r[4];
    constraint state { s[y][3:0] == 4'hA; }
    constraint random { r[z][7:4] == 4'h5; }
  endclass

  C c;
  bit failed, wrong, low_differs, other_differs;
  bit seen_y[4], seen_z[4];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.r[c.z][7:4] != 4'h5) wrong = 1;
      if (c.r[c.z][3:0] != 4'h5) low_differs = 1;
      for (int j = 0; j < 4; j++) if (j != c.z && c.r[j][7:4] != 4'h5) other_differs = 1;
      seen_y[c.y] = 1;
      seen_z[c.z] = 1;
    end
    $display("failed: %0d", failed);
    $write("state element ends in A:");
    foreach (seen_y[j]) if (seen_y[j]) $write(" %0d", j);
    $display("\nwrong upper bits: %0d", wrong);
    $display("lower bits are free: %0d", low_differs);
    $display("upper bits of another element are free: %0d", other_differs);
    $write("random element:");
    foreach (seen_z[j]) if (seen_z[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
