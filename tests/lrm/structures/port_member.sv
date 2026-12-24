// 23.3.3.2, 6.5: single members can be connected to ports, input and output,
// of a packed as of an unpacked structure.
module inv (input logic [3:0] i, output logic [3:0] o);
  assign o = ~i;
endmodule

module t;
  struct packed {
    logic [3:0] h;
    logic [3:0] l;
  } p;
  struct {
    logic [3:0] a;
    logic [3:0] b;
  } s;

  inv u1 (.i(p.h), .o(p.l));
  inv u2 (.i(s.a), .o(s.b));

  initial begin
    p.h = 4'h1;
    s.a = 4'h2;
    #1 $display("%h %h %h", p, s.a, s.b);
    p.h = 4'h5;
    #1 $display("%h %h %h", p, s.a, s.b);
  end
endmodule
