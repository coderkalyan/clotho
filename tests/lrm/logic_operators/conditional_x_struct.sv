// 11.4.11, Table 7-1: with an ambiguous condition, unpacked structures that differ
// give default values in every member, also in the members that match.
module t;
  typedef struct {
    int a;
    logic [3:0] b;
  } s_t;
  logic cx = 1'bx;
  s_t p, q, r;
  initial begin
    p.a = 5; p.b = 4'b0110;
    q.a = 5; q.b = 4'b0110;
    r = cx ? p : q;
    $display("equal: %0d %b", r.a, r.b);
    q.a = 6;
    r = cx ? p : q;
    $display("a differs: %0d %b", r.a, r.b);
    q.a = 5; q.b = 4'b0111;
    r = cx ? p : q;
    $display("b differs: %0d %b", r.a, r.b);
  end
endmodule
