// 10.2 (Table 10-1), A.8.5: the operands of a concatenation target can be a
// structure member, an array element, a queue element and a class property.
// Each takes its own bits, and what stands beside it does not change.
module t;
  class holder;
    logic [3:0] e, f, g;
  endclass
  struct {
    logic [3:0] a;
    logic [3:0] b;
  } s;
  logic [3:0] m [0:2];
  logic [3:0] q [$];
  holder      obj;
  int         i = 1;
  initial begin
    obj = new;
    obj.e = 4'h0;
    obj.g = 4'h0;
    s.b = 4'h0;
    m[0] = 4'h0;
    m[2] = 4'h0;
    q.push_back(4'h0);
    q.push_back(4'h0);
    q.push_back(4'h0);
    {s.a, m[i], q[1], obj.f} = 16'habcd;
    $display("member %h beside %h", s.a, s.b);
    $display("array %h beside %h %h", m[1], m[0], m[2]);
    $display("queue %h beside %h %h", q[1], q[0], q[2]);
    $display("property %h beside %h %h", obj.f, obj.e, obj.g);
  end
endmodule
