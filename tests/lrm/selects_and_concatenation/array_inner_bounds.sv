// 11.5.2, 7.4.5: each dimension has its own bounds; an address past the end of
// one row is invalid and does not name the start of the next row.
module t;
  logic [7:0] twod [0:1][0:1] = '{'{8'h5A, 8'h5A}, '{8'h5A, 8'h5A}};
  int         j = 2;
  initial begin
    $display("read %b", twod[0][j]);
    twod[0][j] = 8'hFF;
    $display("write %h %h %h %h", twod[0][0], twod[0][1], twod[1][0], twod[1][1]);
  end
endmodule
