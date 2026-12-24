// A.8.3, by a ruling: d = new[3] is a blocking assignment but not an operator_assignment, so it
// cannot be inside an expression, although 11.3.6 speaks of "a blocking assignment".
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
    f = (d = new[3]);
    $display("size=%0d", e.size());
  end
endmodule
