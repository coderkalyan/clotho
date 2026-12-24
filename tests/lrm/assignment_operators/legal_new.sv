// A.8.3, by a ruling: only an operator_assignment can be in an expression, and new is not an
// expression, so an assignment inside one takes an existing handle or array.
module top;
  class Item;
    int id = 7;
  endclass
  Item g, h;
  int d[], e[], f[];
  initial begin
    g = new;
    e = new[3];
    if ((h = g) != null) $display("id=%0d", g.id);
    f = (d = e);
    $display("size=%0d", e.size());
  end
endmodule
