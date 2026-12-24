interface class A;
  pure virtual function int f();
endclass

interface class B;
  pure virtual function string f();
endclass

interface class J extends A, B; pure virtual function int f(); endclass

module top;
endmodule
