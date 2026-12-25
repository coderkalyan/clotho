// 11.2.2, 10.3: a structure is copied as a whole by a continuous assignment, to
// a variable or a net, again whenever any member of the source changes.
module t;
  typedef struct {
    logic [3:0] a;
    logic [3:0] b;
  } st;
  st x, y;
  wire st w = x;

  assign y = x;

  initial begin
    x.a = 4'h1;
    x.b = 4'h2;
    #1 $display("%h %h %h %h", y.a, y.b, w.a, w.b);
    x.b = 4'h3;
    #1 $display("%h %h %h %h", y.a, y.b, w.a, w.b);
    x.a = 4'h4;
    #1 $display("%h %h %h %h", y.a, y.b, w.a, w.b);
  end
endmodule
