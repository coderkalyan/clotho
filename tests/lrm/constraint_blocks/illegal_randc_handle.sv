// An object handle is not declared randc.
module t;
  class Inner;
    rand bit [1:0] x;
  endclass

  class C;
    randc Inner inner;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
