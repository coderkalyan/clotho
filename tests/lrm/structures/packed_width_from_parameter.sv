// 7.2.1: the layout of a packed structure whose member width is a parameter
// differs between instances.
module sub #(parameter int W = 4) ();
  typedef struct packed {
    logic [W-1:0] a;
    logic [3:0]   b;
    logic [W-1:0] c;
  } pt;
  pt v;
endmodule

module t;
  sub #(.W(4)) u1 ();
  sub #(.W(8)) u2 ();

  initial begin
    u1.v = 12'hABC;
    u2.v = 20'h12345;
    $display("%h %h %h", u1.v.a, u1.v.b, u1.v.c);
    $display("%h %h %h", u2.v.a, u2.v.b, u2.v.c);
  end
endmodule
