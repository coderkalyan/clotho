// 11.3.6: an assignment to a class variable yields the handle, which can be compared with null.
module top;
  class Item;
    int id;
  endclass
  Item n, h;
  initial begin
    n = new;
    n.id = 7;
    if ((h = n) != null) $display("id=%0d", h.id);
    n = null;
    if ((h = n) == null) $display("null");
  end
endmodule
