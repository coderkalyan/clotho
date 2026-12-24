// ANSI explicit ports of each direction, on objects declared later in the body.
module mymod(output .P1(r[3:0]), output .P2(r[7:4]), ref .Y(x), input R);
  logic [7:0] r;
  int x;
  initial r = 8'h3c;
  task bump();
    x = x + 1;
  endtask
endmodule

module top;
  wire [3:0] p1, p2;
  int y;
  mymod u(.P1(p1), .P2(p2), .Y(y), .R(1'b1));
  initial begin
    #1;
    $display("P1=%h P2=%h R=%b", p1, p2, u.R);
    y = 41;
    u.bump();
    $display("Y=%0d", y);
  end
endmodule
