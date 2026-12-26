// For a multidimensional array the members of a unique group are its leaf elements, not
// its rows (18.5.4).
module t;
  class C;
    rand bit [1:0] m[2][2];
    constraint u { unique {m}; }
  endclass

  C c;
  bit [3:0] used;
  bit distinct;

  initial begin
    c = new;
    distinct = 1;
    repeat (100) begin
      if (c.randomize() != 1) distinct = 0;
      used = 0;
      foreach (c.m[i, j]) used[c.m[i][j]] = 1;
      if (used != 4'b1111) distinct = 0;
    end
    $display("leaves distinct: %0d", distinct);
  end
endmodule
