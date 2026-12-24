interface class I;
  pure virtual function int f(int a = 1);
endclass

class C implements I; virtual function int f(int a); return a; endfunction endclass

module top;
endmodule
