// 10.9.1, 10.9.2, 6.22.1: a vector member or element is a unit for type keys, so logic does not
// match its bits; when the vector is itself the target, its bits are the elements.
module top;
  struct { logic [7:0] v; logic b; } s;
  logic [7:0] a [2];
  logic [3:0] t;
  initial begin
    s = '{logic:1, default:0};
    $display("member: %b %b", s.v, s.b);
    a = '{logic:1, default:0};
    $display("element: %b %b", a[0], a[1]);
    t = '{logic:1, default:0};
    $display("target: %b", t);
  end
endmodule
