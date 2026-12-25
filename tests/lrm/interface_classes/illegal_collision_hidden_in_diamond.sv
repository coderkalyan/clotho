interface class I;
  parameter int N = 1;
endclass

interface class A extends I;
  parameter int N = 2;
endclass

interface class B extends I;
endclass

interface class J extends A, B; endclass

module top;
endmodule
