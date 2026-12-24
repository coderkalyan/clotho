// Nonblocking: the element and part-select indices are evaluated before the delay.
module t;
  logic [7:0] m [0:1] = '{8'h5a, 8'h5a};
  logic [3:0] src = 4'hf;
  int i = 0, j = 0;
  initial begin
    m[i][j +: 4] <= #5 src;
    i = 1;
    j = 4;
    src = 4'h0;
    #4 $display("t=4 %h %h", m[0], m[1]);
    #2 $display("t=6 %h %h", m[0], m[1]);
  end
endmodule
