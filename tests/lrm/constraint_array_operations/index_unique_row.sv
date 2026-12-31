// The members of unique {m[y]} are the elements of the row that y selects (18.5.4). The other row
// is not constrained. All 6 elements together could not differ, since they have 4 values. y is
// limited to the rows of m (ruling).
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] m[2][3];
    constraint u { unique {m[y]}; }
  endclass

  C c;
  bit failed;
  bit repeated[2];  // [1]: in the selected row, [0]: in the other row
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 2; i++)
        if (c.m[i][0] == c.m[i][1] || c.m[i][0] == c.m[i][2] || c.m[i][1] == c.m[i][2])
          repeated[i == c.y] = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value in the selected row: %0d", repeated[1]);
    $display("repeated value in the other row: %0d", repeated[0]);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
