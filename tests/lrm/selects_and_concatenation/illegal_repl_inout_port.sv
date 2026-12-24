// 11.4.12.1: nor must such an expression be connected to an inout port.
module src(inout wire [3:0] io);
  assign io = 4'b1001;
endmodule

module t;
  wire [1:0] p, q;
  src u(.io({p, {1{q}}}));
  initial #1 $display("%b %b", p, q);
endmodule
