// The members of a unique group are of equivalent type, which byte and bit [7:0] are not.
module t;
  class C;
    rand byte a;
    rand bit [7:0] b;
    constraint c { unique {a, b}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
