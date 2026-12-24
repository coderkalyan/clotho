interface class Marker;
endclass

interface class I;
  pure virtual function string f();
endclass

interface class J extends I;
endclass

class Base implements Marker, J;
  virtual function string f();
    return "Base";
  endfunction
endclass

class D extends Base;
  virtual function string f();
    return "D";
  endfunction
endclass

module top;
  D d;
  Marker m;
  I i;
  int ok;
  initial begin
    d = new;
    m = d;
    ok = $cast(i, m);
    $display("%0d", ok);
    $display("%s", i.f());
  end
endmodule
