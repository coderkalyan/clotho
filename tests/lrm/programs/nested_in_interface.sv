// 24.3: a program may be nested in an interface.
interface bus;
  int shared = 4;
  program p;
    initial $display("%m shared=%0d", shared);
  endprogram
endinterface

module top;
  bus i();
endmodule
