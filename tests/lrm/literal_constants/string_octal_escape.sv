// 5.9.1, Table 5-1: \ddd takes 1 to 3 octal digits; a fourth digit, or an 8, is a
// character of its own.
module t;
  logic [31:0] v;
  initial begin
    v = "\7";
    $display("one digit %h", v);
    v = "\12G";
    $display("two digits %h", v);
    v = "\1012";
    $display("three digits %h", v);
    v = "\18";
    $display("before 8 %h", v);
    v = "\377";
    $display("largest %h", v);
  end
endmodule
