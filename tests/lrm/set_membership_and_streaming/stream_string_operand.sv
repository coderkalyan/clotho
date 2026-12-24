// 11.4.14.1, 6.24.3: a string operand is streamed as a dynamic array of bytes, first character first.
module top;
  string s = "abcd";
  logic [31:0] r;
  initial begin
    r = {>>{s}};
    $display("operand %h", r);
  end
endmodule
