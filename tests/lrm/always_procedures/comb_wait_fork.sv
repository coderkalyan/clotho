// 9.2.2.2.2: always_comb shall not contain wait fork, a statement that blocks
// (9.6.1) and is listed among the time-controlling ones (13.4).
module top;
  int a, y;
  always_comb begin
    y = a;
    wait fork;
  end
endmodule
