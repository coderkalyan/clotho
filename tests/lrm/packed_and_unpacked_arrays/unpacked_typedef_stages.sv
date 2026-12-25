module top;
  typedef bit [1:5] bsix;
  typedef bsix mem_type [0:3];
  mem_type ba [0:7];
  mem_type row;
  initial begin
    ba[7][3] = 5'd9;
    ba[7][0] = 5'd4;
    row = ba[7];
    $display("%0d %0d %0d %0d", row[0], row[1], row[2], row[3]);
    ba[5] = row;
    $display("%0d %0d", ba[5][3], ba[4][3]);
  end
endmodule
