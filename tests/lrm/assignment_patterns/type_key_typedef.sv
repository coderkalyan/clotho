// 10.9.2, 6.22.1 b): a simple typedef and the type it renames match as keys, both ways.
module top;
  typedef int word_t;
  struct { word_t w; byte b; } s;
  struct { int i; byte b; } t;
  initial begin
    s = '{int:5, default:1};
    $display("%0d %0d", s.w, s.b);
    t = '{word_t:6, default:1};
    $display("%0d %0d", t.i, t.b);
  end
endmodule
