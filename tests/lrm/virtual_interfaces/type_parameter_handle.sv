// A virtual interface type can be the value of a type parameter.
interface bus;
  int x = 0;
endinterface

class box #(type T = int);
  T item;
  function void put(T i);
    item = i;
  endfunction
endclass

module top;
  bus a();
  bus b();

  initial begin
    box #(virtual bus) p;
    p = new;
    $display("%b", p.item == null);
    p.put(b);
    p.item.x = 1;
    $display("%0d %0d", a.x, b.x);
  end
endmodule
