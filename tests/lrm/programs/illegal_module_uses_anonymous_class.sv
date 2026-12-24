// 24.6: a class of an anonymous program is accessible only to programs.
program;
  class C;
    int v;
  endclass
endprogram

module top;
  C c;
endmodule
