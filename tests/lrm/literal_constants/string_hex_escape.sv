// 5.9.1, Table 5-1: \xdd takes 1 to 2 hexadecimal digits of either case; a third
// digit is a character of its own.
module t;
  logic [31:0] v;
  initial begin
    v = "\x4G";
    $display("one digit %h", v);
    v = "\xaF";
    $display("two digits %h", v);
    v = "\x41B";
    $display("third digit %h", v);
  end
endmodule
