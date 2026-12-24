// macromodule defines a module just as module does; the end label repeats its name.
macromodule inv(input wire [1:0] a, output wire [1:0] y);
  assign y = ~a;
endmodule : inv

module top;
  wire [1:0] y;
  inv u(2'b01, y);
  initial begin
    #1;
    $display("y=%b", y);
  end
endmodule
