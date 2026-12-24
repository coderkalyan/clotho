// 9.4.1, 9.4.5: an intra-assignment delay with one x or z bit is a zero delay. A blocking
// assignment does not advance time; a nonblocking one keeps its place among plain ones.
`timescale 1ns/1ns
module t;
  localparam logic [3:0] D = 4'b1x01;
  logic [3:0] with_z = 4'b1z01;
  int q = 0, a = 0, b = 0, c = 0;
  initial begin
    #10;
    q = #(4'b1x01) 1;
    $display("blocking literal %0d at %0d", q, $time);
    q = #(D) 2;
    $display("blocking parameter %0d at %0d", q, $time);
    q = #(with_z) 3;
    $display("blocking variable %0d at %0d", q, $time);
    a <= #(4'b1x01) 1;
    a <= 2;
    b <= #(D) 1;
    b <= 2;
    c <= 2;
    c <= #(D) 1;
    #20 $display("nonblocking literal first %0d", a);
    $display("nonblocking parameter first %0d", b);
    $display("nonblocking parameter last %0d", c);
  end
endmodule
