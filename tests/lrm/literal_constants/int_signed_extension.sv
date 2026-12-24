// 5.7.1: a sized signed literal is sign-extended when assigned, whether or not
// the target is signed; an x or z sign bit fills with itself (11.8.4).
module t;
  logic [7:0] u;
  logic signed [7:0] s;
  initial begin
    u = 4'shf;
    $display("signed literal, unsigned target %b", u);
    s = 4'hf;
    $display("unsigned literal, signed target %b", s);
    u = 4'sbz;
    $display("signed z %b", u);
    u = 4'sbx001;
    $display("signed x %b", u);
  end
endmodule
