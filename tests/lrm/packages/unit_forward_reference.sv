// 3.12.1: only the part of the compilation-unit scope before a reference is searched.
module top;
  initial $display("b %0d", b);
endmodule

int b = 3;
