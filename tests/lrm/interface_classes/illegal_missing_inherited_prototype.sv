interface class I;
  pure virtual function int f();
endclass

interface class J extends I;
  pure virtual function int g();
endclass

class C implements J; virtual function int g(); return 1; endfunction endclass

module top;
endmodule
