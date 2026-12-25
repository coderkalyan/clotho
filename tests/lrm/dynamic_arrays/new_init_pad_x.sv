// 7.5.1: padding uses the default value of the element type, x for a 4-state type.
module test;
  logic [3:0] f[1];
  logic [3:0] d[];
  initial begin
    f[0] = 4'd5;
    d = new[3](f);
    $display("%b %b %b", d[0], d[1], d[2]);
  end
endmodule
