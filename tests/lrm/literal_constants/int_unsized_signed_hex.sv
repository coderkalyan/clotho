// 5.7.1: an unsized signed literal is wide enough for its value and a sign bit, so
// one with bit 31 set needs 33 bits and is positive.
module t;
  longint v;
  initial begin
    v = 'sh8000_0000;
    $display("%0d", v);
  end
endmodule
