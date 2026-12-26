// local:: is allowed in an inline constraint block only, not in a constraint of a class.
module t;
  int lim = 100;

  class C;
    rand bit [15:0] x;
    constraint low { x < local::lim; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
