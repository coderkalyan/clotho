// 18.5: the expression of this constraint has no side effects.
module top;
  class Item;
    rand int x;
    int lo;
    constraint bound { x > lo; }
  endclass
  Item it;
  initial begin
    it = new;
    it.lo = 4;
    $display("lo=%0d", it.lo);
  end
endmodule
