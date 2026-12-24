// 11.4.12, 11.5.1: a part-select partly out of range still takes its full
// width of the value; the bits that fall outside are dropped, not passed on.
module t;
  logic [3:0] a, c;
  logic [7:0] v = 8'h00;
  int         i = 6;
  initial begin
    {a, v[i +: 4], c} = 12'b1010_0110_1100;
    $display("%b %b %b", a, v, c);
  end
endmodule
