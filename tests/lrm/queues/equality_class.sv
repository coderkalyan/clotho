// 11.4.5: queues of class handles are equal when the handles are; the contents of
// the objects are not compared.
module top;
  class Item;
    int v = 1;
  endclass

  Item x, y;
  Item a[$], b[$], c[$];

  initial begin
    x = new;
    y = new;
    a.push_back(x);
    b.push_back(x);
    c.push_back(y);
    $display("same object %0d", a == b);
    $display("equal contents %0d", a == c);
  end
endmodule
