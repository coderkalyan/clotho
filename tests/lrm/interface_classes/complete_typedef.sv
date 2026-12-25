interface class I #(type T = int);
  pure virtual function T get();
endclass

typedef I#(byte) IB;

class C implements IB;
  virtual function byte get();
    return 3;
  endfunction
endclass

interface class J extends IB;
endclass

class D implements J;
  virtual function byte get();
    return 4;
  endfunction
endclass

module top;
  C c;
  D d;
  I#(byte) i;
  initial begin
    c = new;
    d = new;
    i = c;
    $display("implements typedef: %0d", i.get());
    i = d;
    $display("extends typedef: %0d", i.get());
  end
endmodule
