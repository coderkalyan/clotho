interface class A;
  pure virtual function int f();
endclass

interface class B;
  pure virtual function int f();
endclass

interface class J extends A, B; endclass

module top;
endmodule
