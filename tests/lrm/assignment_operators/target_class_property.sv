// 11.4.1, 11.4.2, 8.9: class properties are targets, per object or shared when static.
// 8.23, by a ruling: a static property is also a target when named through its class, although
// variable_lvalue in A.8.5 omits the class scope.
module top;
  class Item;
    static int current = 0;
    static int n = 1;
    int id;
    function new();
      id = ++current;
    endfunction
    function void bump();
      this.id += 10;
    endfunction
  endclass
  Item p, q;
  initial begin
    p = new;
    q = new;
    q.bump();
    p.id--;
    $display("p=%0d q=%0d current=%0d", p.id, q.id, p.current);
    Item::n += 4;
    Item::n++;
    $display("class scope n=%0d", Item::n);
  end
endmodule
