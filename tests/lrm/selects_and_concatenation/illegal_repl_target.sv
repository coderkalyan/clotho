// 11.4.12.1: a target must not contain a replication, however deep and even
// with a multiplier of one.
module src(output logic [3:0] o);
  assign o = 4'b1001;
endmodule

module t;
  logic [1:0] a, b;
  wire  [1:0] p, q;
  src u(.o({p, q}));
  initial begin
    {a, {1{b}}} = 4'b0110;
    #1 $display("%b %b %b %b", a, b, p, q);
  end
endmodule
