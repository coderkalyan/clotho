interface class I;
  pure virtual function string fbase();
  pure virtual function string fext();
endclass

class Base;
  virtual function string fbase();
    return "Base.fbase";
  endfunction
endclass

class Ext extends Base implements I;
  virtual function string fext();
    return "Ext.fext";
  endfunction
endclass

class Last extends Ext;
  virtual function string fbase();
    return "Last.fbase";
  endfunction
endclass

module top;
  Ext e;
  Last l;
  I i;
  initial begin
    e = new;
    l = new;
    i = e;
    $display("Ext: %s %s", i.fbase(), i.fext());
    i = l;
    $display("Last: %s %s", i.fbase(), i.fext());
  end
endmodule
