// The port list gives the order of the ports, not the declarations in the body.
module m(x, y);
  input [3:0] y;
  input [3:0] x;
  initial begin
    #1;
    $display("x=%h y=%h", x, y);
  end
endmodule

module top;
  m u(4'h1, 4'h2);
endmodule
