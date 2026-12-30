// 11.4.14.4, Table 7-1: a nonexistent struct entry packs each member's own value, its declared one if it has one.
module top;
  typedef struct {
    byte a = 8'h5A;
    logic [7:0] b;
  } pair_t;
  pair_t x;
  pair_t q [$];
  logic [31:0] r;
  initial begin
    x.a = 8'h11;
    x.b = 8'h22;
    q.push_back(x);
    r = {>>{q with [0:1]}};
    $display("%h", r);
  end
endmodule
