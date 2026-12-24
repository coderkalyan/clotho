// 18.5: ++ is not allowed in the expression of a constraint.
module top;
  class Item;
    rand int x;
    int lo;
    constraint bound { x > lo++; }
  endclass
  Item it;
  initial begin
    it = new;
    it.lo = 4;
    $display("lo=%0d", it.lo);
  end
endmodule
