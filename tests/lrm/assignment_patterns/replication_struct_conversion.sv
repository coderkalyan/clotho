// 10.9.2: each member expression is evaluated in the context of an assignment to the type of the
// corresponding member, also where a replication gives one expression to members of several types.
module top;
  typedef struct { int a; real b; } int_real_t;
  typedef struct { byte a; int b; } byte_int_t;
  typedef struct { logic [7:0] a; logic [15:0] b; } narrow_wide_t;
  typedef struct { logic [15:0] a; string b; } bits_text_t;
  int_real_t m;
  byte_int_t n;
  narrow_wide_t w;
  bits_text_t t;
  initial begin
    m = '{2{3}};
    $display("integer and real: %0d %.1f", m.a, m.b);
    n = '{2{300}};
    $display("narrow and wide: %0d %0d", n.a, n.b);
    w = '{2{'1}};
    $display("unsized ones: %h %h", w.a, w.b);
    t = '{2{"ab"}};
    $display("bits and string: %h %s", t.a, t.b);
  end
endmodule
