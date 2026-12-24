interface class I;
  pure virtual function string f();
endclass

class Base;
  virtual function string f();
    return "Base";
  endfunction
endclass

class Ext extends Base implements I;
  function string f();
    return "Ext";
  endfunction
endclass

module top;
  Ext e;
  I i;
  initial begin
    e = new;
    i = e;
    $display("%s", i.f());
  end
endmodule
