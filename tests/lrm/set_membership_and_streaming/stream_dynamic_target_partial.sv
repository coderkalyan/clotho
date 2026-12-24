// 11.4.14: a dynamic target gets the fewest elements that hold the stream, zero-filled on the right.
module top;
  logic [39:0] a = 40'h1122334455;
  int d [];
  initial begin
    d = {>>{a}};
    $display("grown to %0d: %h %h", d.size(), d[0], d[1]);
  end
endmodule
