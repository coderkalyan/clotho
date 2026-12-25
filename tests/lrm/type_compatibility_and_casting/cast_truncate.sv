// A cast to a narrower type drops the high bits, as the assignment it stands for does.
module top;
  typedef enum bit [1:0] {A, B} two_t;
  typedef struct packed {bit [7:0] a; bit [15:0] b;} s_t;
  int wide = 300;
  int word = 32'h0B123456;
  byte b;
  s_t s;
  int ok;
  initial begin
    $display("byte %0d", byte'(wide));
    $display("enum %0d", two_t'(7));
    s = s_t'(word);
    $display("struct %h %h", s.a, s.b);
    ok = $cast(b, wide);
    $display("dynamic %0d %0d", ok, b);
  end
endmodule
