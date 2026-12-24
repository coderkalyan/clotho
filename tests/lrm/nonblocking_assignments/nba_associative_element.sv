// 10.4.2, 6.24.3: an associative array is a dynamically sized array.
module top;
  int aa [int];

  initial begin
    aa[4] = 5;
    aa[4] <= 1;
  end
endmodule
