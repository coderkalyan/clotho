// 11.4.14: the stream is implicitly cast to the target's type, so an enum target needs no written cast.
module top;
  typedef enum logic [1:0] {A = 1, B = 2} e_t;
  logic [1:0] v = 2'b10;
  e_t e;
  initial begin
    e = {>>{v}};
    $display("%s", e.name());
  end
endmodule
