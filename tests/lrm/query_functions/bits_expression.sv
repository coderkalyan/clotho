// 20.6.2, 11.6.1: the operand of $bits is sized on its own.
module top;
  logic [7:0]  a, b;
  logic [15:0] w;
  logic        c;
  logic [63:0] r;
  int          m[4];
  initial begin
    r = $bits(a + b);
    $display("a+b %0d", r);
    $display("a+w %0d", $bits(a + w));
    $display("a<<w %0d", $bits(a << w));
    $display("a==w %0d", $bits(a == w));
    $display("c?a:w %0d", $bits(c ? a : w));
    $display("concatenation %0d", $bits({a, w}));
    $display("replication %0d", $bits({3{a}}));
    $display("part-select %0d", $bits(a[6:3]));
    $display("bit-select %0d", $bits(a[2]));
    $display("unpacked slice %0d", $bits(m[1:2]));
    $display("size cast %0d", $bits(17'(a)));
    $display("sized literal %0d", $bits(12'h5));
    $display("string literal %0d", $bits("abc"));
  end
endmodule
