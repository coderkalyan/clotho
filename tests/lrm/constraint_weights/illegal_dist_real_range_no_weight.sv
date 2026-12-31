// A range of real values needs a weight.
module t;
  class C;
    rand real r;
    constraint c { r dist {[1.0:2.0]}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
