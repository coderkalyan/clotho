// Unpacked structs of one declaration, or of one type under two names, are equivalent.
module top;
  struct {int A; int B;} AB1, AB2;
  typedef struct {int A; int B;} ab_t;
  typedef ab_t renamed_t;
  ab_t v;
  renamed_t w;
  initial begin
    AB1.A = 1;
    AB1.B = 2;
    AB2 = AB1;
    $display("anonymous %0d %0d %b", AB2.A, AB2.B, AB1 == AB2);
    v.A = 3;
    v.B = 4;
    w = v;
    $display("renamed %0d %0d %b", w.A, w.B, v == w);
  end
endmodule
