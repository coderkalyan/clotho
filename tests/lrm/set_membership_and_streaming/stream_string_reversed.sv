// 11.4.14.2, 6.24.3: << with byte slices reverses the characters of a string.
module top;
  string s = "abcd";
  string t;
  initial begin
    t = {<<byte{s}};
    $display("target %s", t);
  end
endmodule
