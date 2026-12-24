// 18.13.2: the legal form of the range_*_illegal designs, which differ in line 5.
module top;
  int unsigned v;
  initial begin
    v = $urandom_range(7, 0);
    $display("in range: %b", v <= 7);
  end
endmodule
