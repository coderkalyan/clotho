// A.2.9: one modport declaration can define several modports. A direction, or
// import, holds until the next one, a prototype can follow a plain name, and
// each group can have an attribute.
interface bus;
  logic [7:0] a = 8'd1, b = 8'd2, c, d = 8'd4;
  modport left (input a, b, output c, input d),
          right ((* note = "r" *) input c, (* note *) import succ, function int pred(int x));
  function int succ(int x);
    return x + 1;
  endfunction
  function int pred(int x);
    return x - 1;
  endfunction
endinterface

module l (bus.left p);
  initial #1 p.c = p.a + p.b + p.d;
endmodule

module r (bus.right p);
  initial #2 $display("c=%0d succ=%0d pred=%0d", p.c, p.succ(7), p.pred(7));
endmodule

module top;
  bus b();
  l u1(.p(b));
  r u2(.p(b));
endmodule
