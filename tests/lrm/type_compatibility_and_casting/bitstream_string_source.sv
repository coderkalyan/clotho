// A string gives 8 bits for each character, its first in the most significant bits; an array of
// strings gives as many bits as all their characters together.
module top;
  typedef logic [23:0] three_t;
  string s = "abc";
  string list [];
  initial begin
    $display("string %h", three_t'(s));
    list = '{"ab", "c"};
    $display("array %h", three_t'(list));
  end
endmodule
