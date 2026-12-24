// 18.17.7: data is passed with the syntax of a task call, including defaults,
// empty arguments and binding by name.
module top;
  initial
    randsequence (main)
      main : show show() show(5) show(, 6) show(.b(7)) ;
      show (int a = 1, int b = 2) : { $display("a=%0d b=%0d", a, b); } ;
    endsequence
endmodule
