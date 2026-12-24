// An output port whose type is a nettype is a net of that nettype, not a variable:
// it may have two drivers, and the resolution function combines them.
package np;
  function automatic logic [3:0] merge(input logic [3:0] driver []);
    merge = 4'h0;
    foreach (driver[i]) merge |= driver[i];
  endfunction
  nettype logic [3:0] or_net with merge;
endpackage

module m import np::*; (output or_net q);
  assign q = 4'h1;
  assign q = 4'h4;
endmodule

module top;
  m u(.q());
  initial begin
    #1;
    $display("%h", u.q);
  end
endmodule
