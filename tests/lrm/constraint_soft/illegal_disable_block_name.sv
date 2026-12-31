// disable soft refers to a random variable, not to the constraint block that has the soft constraint.
module t;
  class C;
    rand bit [1:0] x;
    constraint a { soft x == 1; }
    constraint b { disable soft a; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
