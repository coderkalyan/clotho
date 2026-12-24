interface class PutI;
  pure virtual function void put(int a);
endclass

interface class GetI;
  pure virtual function int get();
endclass

class Box implements PutI, GetI;
  int v;
  virtual function void put(int a);
    v = a;
  endfunction
  virtual function int get();
    return v;
  endfunction
endclass

module top;
  Box b, b2;
  PutI p;
  GetI g;
  int ok;
  initial begin
    b = new;
    p = b;
    ok = $cast(g, p);
    p.put(42);
    $display("to interface: %0d %0d", ok, g.get());
    $cast(b2, p);
    p.put(43);
    $display("to class: %0d", b2.v);
  end
endmodule
