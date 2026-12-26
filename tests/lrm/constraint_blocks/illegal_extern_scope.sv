// An external constraint block is in the same scope as its class.
class C;
  rand bit [3:0] x;
  constraint c;
endclass

module t;
  constraint C::c { x < 9; }

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
