// A row selected by the loop variable is an array, whose elements are the members of the
// group. Each row is a group of its own (18.5.4, 18.5.7.1).
module t;
  class C;
    rand bit [1:0] m[2][3];
    constraint u { foreach (m[i]) unique {m[i]}; }
  endclass

  C c;
  bit failed, repeat_in_row, repeat_in_column;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 2; i++)
        if (c.m[i][0] == c.m[i][1] || c.m[i][0] == c.m[i][2] || c.m[i][1] == c.m[i][2])
          repeat_in_row = 1;
      if (c.m[0][0] == c.m[1][0]) repeat_in_column = 1;
    end
    $display("failed: %0d", failed);
    $display("a row can repeat a value: %0d", repeat_in_row);
    $display("a column can repeat a value: %0d", repeat_in_column);
  end
endmodule
