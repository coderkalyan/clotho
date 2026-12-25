module test;
  typedef struct packed { bit [3:0] hi; bit [11:0] lo; } fields_t;
  typedef union packed {
    fields_t f;
    bit [15:0] v;
    bit [1:0][7:0] b;
  } u_t;
  typedef union packed {
    bit [7:0] v;
    struct packed { bit [3:0] h, l; } n;
  } byte_t;
  typedef struct packed { bit [3:0] top; byte_t u; bit [3:0] low; } outer_t;
  u_t u;
  outer_t s;

  initial begin
    u.v = 16'habcd;
    $display("fields %h %h bytes %h %h", u.f.hi, u.f.lo, u.b[1], u.b[0]);
    u.f.lo = 12'h123;
    $display("v %h", u.v);
    u.b[1] = 8'h5e;
    $display("v %h hi %h", u.v, u.f.hi);
    s = 16'h1234;
    $display("inside struct %h %h", s.u.v, s.u.n.h);
    s.u.n.l = 4'hf;
    $display("struct %h", s);
  end
endmodule
