interface class I;
  pure virtual function int f();
endclass

interface class A extends I;
  pure virtual function int f();
endclass

interface class B extends I;
endclass

interface class J extends A, B; endclass

module top;
endmodule
