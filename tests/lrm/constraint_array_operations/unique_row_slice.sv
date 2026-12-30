// A slice of a multidimensional array selects rows, and its leaf elements are the members of
// the unique group (18.5.4, 7.4.5). The row outside the slice is free.
module t;
  class C;
    rand bit [1:0] m[3][2];
    constraint u { unique {m[1:2]}; }
  endclass

  C c;
  bit [3:0] used;
  bit failed, repeated, outside_repeats;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      used = 0;
      for (int i = 1; i < 3; i++) for (int j = 0; j < 2; j++) used[c.m[i][j]] = 1;
      if (used != 4'b1111) repeated = 1;
      if (c.m[0][0] == c.m[0][1]) outside_repeats = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value in slice: %0d", repeated);
    $display("row 0 can repeat a value: %0d", outside_repeats);
  end
endmodule
