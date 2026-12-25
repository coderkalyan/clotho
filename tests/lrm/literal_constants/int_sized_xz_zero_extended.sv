// 5.7.1, 11.8.2: the x or z padding of a sized literal stops at its size; a wider
// context extends the unsigned value with zeros.
module t;
  logic [15:0] v;
  initial begin
    v = 12'hx;
    $display("x %b", v);
    v = 8'bz;
    $display("z %b", v);
  end
endmodule
