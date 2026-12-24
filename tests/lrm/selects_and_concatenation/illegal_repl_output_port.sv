// 11.4.12.1: an expression with a replication in it must not be connected to
// an output port.
module src(output logic [3:0] o);
  assign o = 4'b1001;
endmodule

module t;
  logic [1:0] a, b;
  wire  [1:0] p, q;
  src u(.o({p, {1{q}}}));
  initial begin
    {a, b} = 4'b0110;
    #1 $display("%b %b %b %b", a, b, p, q);
  end
endmodule
