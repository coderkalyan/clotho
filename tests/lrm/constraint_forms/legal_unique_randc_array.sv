// A variable and the elements of a rand array form a unique group (18.5.4).
module t;
  class C;
    rand bit [1:0] a;
    rand bit [1:0] r[2];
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
