// In a foreach, each iteration makes a unique group of its own row. The rows are separate
// groups: their 6 elements have only 4 values (18.5.4, 18.5.7.1).
module t;
  class C;
    rand bit [1:0] m[2][3];
    constraint u { foreach (m[i]) unique {m[i]}; }
  endclass

  C c;
  bit failed, repeated;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 2; i++)
        if (c.m[i][0] == c.m[i][1] || c.m[i][0] == c.m[i][2] || c.m[i][1] == c.m[i][2])
          repeated = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value in a row: %0d", repeated);
  end
endmodule
