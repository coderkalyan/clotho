// An external constraint block appears after its class.
module t;
  typedef class C;

  constraint C::c { x < 9; }

  class C;
    rand bit [3:0] x;
    constraint c;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
