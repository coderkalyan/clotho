// 10.9.2, 6.22.1: a type key overrides a default written after it, and int matches bit signed [31:0].
module top;
  struct { logic [7:0] a; bit b; bit signed [31:0] c; string s; } v;
  initial begin
    v = '{int:1, default:0, s:"hi"};
    $display("a=%0d b=%0d c=%0d s=%s", v.a, v.b, v.c, v.s);
  end
endmodule
