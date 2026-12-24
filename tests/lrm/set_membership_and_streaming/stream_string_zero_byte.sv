// 11.4.14, 6.16: a packed value streamed into a string leaves out its zero bytes, as a string never holds "\0".
module top;
  string t;
  logic [31:0] with_zero = 32'h41004243;
  initial begin
    t = {>>{with_zero}};
    $display("zero byte %s %0d", t, t.len());
  end
endmodule
