// No randc variable is a member of a unique group.
module t;
  class C;
    rand bit [1:0] a;
    randc bit [1:0] b;
    constraint u { unique {a, b}; }
  endclass

  C c;

  initial begin
    c = new;
    $display("returned %0d, equal: %0d", c.randomize(), c.a == c.b);
  end
endmodule
