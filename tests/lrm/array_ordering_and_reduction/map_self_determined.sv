// 7.12.5: the with expression is self-determined: 100+100 is -56 in 8 bits, then shifted.
module top;
  byte b[] = '{100, 10};
  byte one = 1;
  byte r[];
  initial begin
    r = b.map() with ((item + item) >>> one);
    $display("%0d %0d", r[0], r[1]);
  end
endmodule
