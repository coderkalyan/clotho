// A module may contain a specify block.
module cell_m(input wire a, output wire y);
  specify
    (a => y) = 3;
  endspecify
  not (y, a);
endmodule

module top;
  wire y;
  cell_m u(1'b0, y);
  initial begin
    #10;
    $display("y=%b", y);
  end
endmodule
