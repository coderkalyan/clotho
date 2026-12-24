// 3.12.1, 26.2: a net declaration in $unit, as in a package, has no implicit continuous assignment.
wor [1:0] bus = 2'b01;

module top;
  initial $display("done");
endmodule
