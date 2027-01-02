// 10.6.2, 25.5: a variable forced and released through a modport port, assigned only
// procedurally.
interface pair_if;
  logic [1:0] v;
  modport user(ref v);
endinterface

module child(pair_if.user p);
  initial begin
    p.v = 2'b10;
    force p.v = 2'b01;
    #1 $display("%b", p.v);
    release p.v;
    p.v = 2'b11;
    #1 $display("%b", p.v);
  end
endmodule

module top;
  pair_if i();
  child u(i);
endmodule
