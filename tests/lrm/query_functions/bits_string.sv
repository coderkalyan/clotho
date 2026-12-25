// 20.6.2, 6.24.3: a string is a stream of bytes of its current length.
module top;
  string s;
  initial begin
    $display("empty %0d", $bits(s));
    s = "hello";
    $display("hello %0d", $bits(s));
    s = "ab";
    $display("ab %0d", $bits(s));
  end
endmodule
