// The elements of a randc array are randc variables, so the array is not in a unique group.
module t;
  class C;
    rand bit [1:0] a;
    randc bit [1:0] r[2];
    constraint u { unique {a, r}; }
  endclass

  C c;
  bit bad;

  initial begin
    c = new;
    repeat (200)
      if (c.randomize() != 1 || c.a == c.r[0] || c.a == c.r[1] || c.r[0] == c.r[1]) bad = 1;
    $display("wrong: %0d", bad);
  end
endmodule
