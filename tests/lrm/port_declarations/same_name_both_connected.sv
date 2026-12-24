// Connecting two implicit ports by their one name leaves neither unconnected. An
// unconnected port would be pulled to 0.
`unconnected_drive pull0
module m(a, a);
  input a;
endmodule
`nounconnected_drive

module top;
  m u(.a(1'bz));
  initial begin
    #1;
    $display("%b", u.a);
  end
endmodule
