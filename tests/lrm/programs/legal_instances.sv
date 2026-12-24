// 24.3: the instances that a program may not contain are legal in a module.
module sub;
  initial #1 $display("module");
endmodule

interface bus;
  int v = 2;
endinterface

program other;
  initial #3 $display("program");
endprogram

module top;
  logic a = 0;
  wire y;
  sub s1();
  bus b1();
  other o1();
  not g1(y, a);
  initial #2 $display("interface=%0d gate=%b", b1.v, y);
endmodule
