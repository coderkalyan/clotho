// An index type wider than a machine word is kept in full (7.12.1, 7.12.4).
module top;
  typedef bit [99:0] wide_t;
  int aa[wide_t];
  wide_t k[$];
  int r[$];
  initial begin
    aa[{20'd1, 80'd5}] = 1;
    aa[100'd5] = 2;
    aa[100'd9] = 1;
    k = aa.find_last_index(x) with (x == 1);
    $display("last_index %h", k[0]);
    r = aa.find(x) with (x.index > 100'd9);
    $display("index above 9: size %0d value %0d", r.size(), r[0]);
  end
endmodule
