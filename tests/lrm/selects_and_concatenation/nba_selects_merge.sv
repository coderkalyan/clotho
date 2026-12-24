// 10.4.2, 11.5.1: a nonblocking assignment to a part-select updates only the
// bits selected, so two of them to one vector both take effect.
module t;
  logic [7:0] v = 8'h00;
  initial begin
    v[3:0] <= 4'h5;
    v[7:4] <= 4'hA;
    #1 $display("%h", v);
  end
endmodule
