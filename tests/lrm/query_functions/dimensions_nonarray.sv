// 20.7: $dimensions is 1 for a string and for an integer type.
module top;
  int    a;
  string b;
  initial begin
    $display("int %0d %0d", $dimensions(a), $unpacked_dimensions(a));
    $display("string %0d %0d", $dimensions(b), $unpacked_dimensions(b));
  end
endmodule
