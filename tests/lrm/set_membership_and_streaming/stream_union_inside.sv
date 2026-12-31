// 11.4.14.1: of an untagged union a stream takes the first member, also of one in an array, a structure or an object. A 2-state member gives no x or z.
module top;
  typedef union {
    bit [7:0] a;
    logic [31:0] b;
  } u_t;
  typedef struct {
    u_t u;
    byte t;
  } s_t;
  class C;
    byte first = 1;
    u_t u;
    byte last = 2;
  endclass
  u_t one, fixed [2];
  s_t s;
  C c = new;
  byte q [$];
  logic [7:0] unknown [$];
  function automatic void show(string name);
    $write("%s:", name);
    foreach (q[i]) $write(" %h", q[i]);
    $display;
  endfunction
  initial begin
    one.b = 32'h11223344;
    fixed = '{one, one};
    s.u = one;
    s.t = 8'h55;
    c.u = one;
    q = {>>{one}}; show("alone");
    q = {>>{fixed}}; show("array");
    q = {>>{fixed with [1:1]}}; show("range");
    q = {>>{s}}; show("structure");
    q = {>>{c}}; show("object");
    {>>{q, s.t}} = {>>{fixed, s}}; show("unpack");
    {>>{c}} = 24'hA1B2C3;
    $display("%h %h %h", c.first, c.u.a, c.last);
    fixed[0].b = 32'hxxxxxxx5;
    unknown = {>>{fixed}};
    $display("%b", unknown[0]);
  end
endmodule
