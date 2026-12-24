// 6.7.1 b): a net may be an unpacked structure of 4-state members; its bits are resolved
// among drivers of the whole and of a member.
module top;
  typedef struct {
    logic a;
    logic [1:0] b;
  } s_t;
  s_t v;
  wire s_t n;
  wire s_t u;
  assign n = v;
  assign n.b = 2'bz1;
  initial begin
    v.a = 1'b1;
    v.b = 2'b0z;
    #1 $display("%b %b", n.a, n.b);
    $display("%b %b", u.a, u.b);
  end
endmodule
