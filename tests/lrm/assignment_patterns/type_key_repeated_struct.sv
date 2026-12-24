// 10.9.2, 6.22.1: if a structure pattern repeats a type key, the last value is used, also when
// the second key is another name for the type.
module top;
  typedef int word_t;
  struct { int a; byte b; } s;
  initial begin
    s = '{int:1, int:2, default:0};
    $display("same name: %0d %0d", s.a, s.b);
    s = '{int:3, word_t:4, default:0};
    $display("other name: %0d %0d", s.a, s.b);
  end
endmodule
