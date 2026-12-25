// 11.2.2, 11.4.5: comparing structures with x or z, here in an element of a
// nested array, is ambiguous unless known bits differ in any member; === and
// !== compare x and z themselves.
module t;
  struct {
    struct {
      logic [1:0] a, b;
    } n[2];
    logic [1:0] t;
  } u, v;

  initial begin
    u.n[0].a = 2'd1;
    u.n[0].b = 2'd1;
    u.n[1].a = 2'b0x;
    u.n[1].b = 2'd1;
    u.t = 2'd1;
    v = u;
    $display("same x %b %b %b %b", u == v, u != v, u === v, u !== v);
    v.n[1].a = 2'b00;
    $display("x and 0 %b %b %b %b", u == v, u != v, u === v, u !== v);
    v.n[1].a = 2'b0z;
    $display("x and z %b %b %b %b", u == v, u != v, u === v, u !== v);
    v.n[1].a = 2'b00;
    v.n[1].b = 2'd2;
    $display("neighbour differs %b %b %b %b", u == v, u != v, u === v, u !== v);
    v.n[1].b = 2'd1;
    v.t = 2'd2;
    $display("outer differs %b %b %b %b", u == v, u != v, u === v, u !== v);
  end
endmodule
