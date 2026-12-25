// 5.7.1: it shall be legal to macro-substitute the size, base and digit tokens.
`define SIZE 12
`define BASE 'h
`define DIGITS a5
module t;
  initial begin
    $display("size %h", `SIZE 'ha5);
    $display("base %h", 12 `BASE a5);
    $display("digits %h", 12'h `DIGITS);
    $display("all %h", `SIZE `BASE `DIGITS);
  end
endmodule
