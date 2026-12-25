// 11.2.2, 23.3.3: a structure passes through input and output ports as a whole,
// again whenever one of its members changes.
typedef struct {
  logic [3:0] a;
  logic [3:0] b;
} st;

module sub (input st i, output st o);
  assign o.a = i.b;
  assign o.b = i.a;
endmodule

module t;
  st x, y;
  sub u (.i(x), .o(y));

  initial begin
    x.a = 4'h1;
    x.b = 4'h2;
    #1 $display("%h %h", y.a, y.b);
    x.b = 4'h3;
    #1 $display("%h %h", y.a, y.b);
  end
endmodule
