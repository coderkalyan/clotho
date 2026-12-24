// 11.4.12: a connection to an output port is a use equivalent to a target, so
// a select of a concatenation is not allowed there.
module src(output logic [3:0] o);
  assign o = 4'b1001;
endmodule

module t;
  logic [1:0] a, b;
  wire  [1:0] p, q;
  src u(.o({p, q}[3:0]));
  initial begin
    {a, b} = 4'b0110;
    #1 $display("%b %b %b %b", a, b, p, q);
  end
endmodule
