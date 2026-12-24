// The returned index keeps the width and sign of the associative index type (7.12.1).
module top;
  typedef bit [3:0] nibble_t;
  int aa[nibble_t];
  nibble_t k[$];
  initial begin
    aa[4'd15] = 1;
    aa[4'd2] = 1;
    aa[4'd9] = 1;
    k = aa.find_last_index(x) with (x == 1);
    $display("last_index %0d", k[0]);
    $display("first_index %b", aa.find_first_index(x) with (x == 1)[0]);
  end
endmodule
