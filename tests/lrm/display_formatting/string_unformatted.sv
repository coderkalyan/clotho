// Without a format specification, a string prints as text in every form of the
// task. A vector that holds text prints a number.
module top;
  string s = "hi";
  logic [23:0] v = "abc";
  initial begin
    $display(s, "|");
    $displayh(s, "|");
    $display(v);
  end
endmodule
