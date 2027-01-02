// 10.6.2, 25.5: a modport port of an interface is the variable of the interface.
interface pair_if;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  modport user(ref v);
endinterface

module child(pair_if.user p);
  initial begin
    p.v[1] = 1'b1;
    release p.v; // illegal
  end
endmodule

module top;
  pair_if i();
  child u(i);
endmodule
