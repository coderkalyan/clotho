// %s pads on the left with spaces up to the field width and never truncates.
module top;
  logic [63:0] v = "hi";
  string s = "hi";
  initial begin
    $display(":%s:", "abc");
    $display(":%3s:", "a");
    $display(":%3s:", "abc");
    $display(":%3s:", "abcdef");
    $display("vector :%4s:%0s:", v, v);
    $display("string :%5s:", s);
  end
endmodule
