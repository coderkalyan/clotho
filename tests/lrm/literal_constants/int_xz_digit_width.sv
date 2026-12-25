// 5.7.1: an x or z digit sets 4 bits in hexadecimal, 3 in octal, 1 in binary.
module t;
  initial begin
    $display("h %b", 12'h1xz);
    $display("o %b", 9'o1xz);
    $display("b %b", 3'b1xz);
  end
endmodule
