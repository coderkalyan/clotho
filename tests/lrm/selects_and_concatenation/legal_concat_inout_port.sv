// 23.3.3.3: a concatenation of nets is a legal connection to an inout port.
module src(inout wire [3:0] io);
  assign io = 4'b1001;
endmodule

module t;
  wire [1:0] p, q;
  src u(.io({p, q}));
  initial #1 $display("%b %b", p, q);
endmodule
