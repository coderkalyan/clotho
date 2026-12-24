// Streams and fixed-size items wider than 64 bits.
module top;
  typedef struct {logic [71:0] v; byte q [$];} wide_t;
  logic [87:0] src = 88'h0123456789ABCDEFAABBCC;
  wide_t w;
  initial begin
    w = wide_t'(src);
    $display("v %h", w.v);
    $display("q %0d: %h %h", w.q.size(), w.q[0], w.q[1]);
  end
endmodule
