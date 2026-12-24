interface class I;
  pure virtual function int f(int a);
endclass

class C implements I; virtual function int f(byte a); return a; endfunction endclass

module top;
endmodule
