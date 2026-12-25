// 5.7.1 and its example 4: an unsized literal whose high-order bit is x or z is
// extended with it to the size of the target, beyond 32 bits too.
module t;
  logic [39:0] v;
  logic signed [39:0] s;
  bit [39:0] b;
  logic [84:0] w;
  initial begin
    v = 'h x;
    $display("hx %h", v);
    v = 'h 3x;
    $display("h3x %h", v);
    v = 'h z3;
    $display("hz3 %h", v);
    v = 'h 0z3;
    $display("h0z3 %h", v);
    v = 'dz;
    $display("dz %h", v);
    v = 'hx3x2x1x0;
    $display("32 bits of digits %h", v);
    s = 'shx;
    $display("signed %h", s);
    b = 'hx3;
    $display("2-state %h", b);
    w = 'hx;
    $display("85 bits %b", w === {85{1'bx}});
  end
endmodule
