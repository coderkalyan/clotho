// 9.2.2.2.1 b): writing m[0] takes only m[0] out of the list; m[1] stays.
module top;
  int m [2];

  always_comb m[0] = m[1] + 1;

  initial begin
    #1 m[1] = 7;
    #1 $display("m[1] changed: m[0]=%0d", m[0]);
  end
endmodule
