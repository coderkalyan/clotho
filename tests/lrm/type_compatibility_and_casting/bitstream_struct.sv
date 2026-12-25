// A struct becomes a bit stream with its first field in the most significant bits, and back.
module top;
  typedef struct {
    shortint address;
    logic [3:0] code;
    byte command [2];
  } control_t;
  typedef logic [35:0] vector_t;
  typedef bit bits_t [36:1];
  control_t p, q;
  vector_t v;
  bits_t b;
  initial begin
    p.address = 16'h1234;
    p.code = 4'hA;
    p.command[0] = 8'h56;
    p.command[1] = 8'h78;
    v = vector_t'(p);
    $display("vector %h", v);
    b = bits_t'(p);
    $display("bits %b %b %b %b", b[36], b[33], b[4], b[1]);
    q = control_t'(b);
    $display("struct %h %h %h %h", q.address, q.code, q.command[0], q.command[1]);
  end
endmodule
