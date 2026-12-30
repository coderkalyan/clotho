// 10.10: an array item is one element if it is compatible with a row of the target, and several if its rows are.
module top;
  typedef byte row_t [2];
  row_t one = '{8'h01, 8'h02};
  row_t two [2] = '{'{8'h03, 8'h04}, '{8'h05, 8'h06}};
  row_t m [3];
  initial begin
    m = {one, two};
    $display("%h %h", m[0][0], m[0][1]);
    $display("%h %h", m[1][0], m[1][1]);
    $display("%h %h", m[2][0], m[2][1]);
  end
endmodule
