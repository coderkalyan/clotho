// The members of a unique group are variables, not other expressions.
module t;
  class C;
    rand bit [7:0] a, b;
    constraint c { unique {a, a + b}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
