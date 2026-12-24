// 24.3: a program shall not contain an interface instance.
interface bus;
  int v = 2;
endinterface

module top;
endmodule

program p;
  bus b1();
  initial #1;
endprogram
