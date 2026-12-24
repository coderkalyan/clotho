// 23.3.3.2: an output can be connected to a concatenation of variables or of
// nets, whose leftmost operand takes the most significant bits.
module child(output logic [4:0] o);
  initial o = 5'b10110;
endmodule

module top;
  logic [1:0] vh;
  logic [2:0] vl;
  wire nh;
  wire [3:0] nl;
  child a({vh, vl});
  child b({nh, nl});

  initial begin
    #1 $display("variables %b %b", vh, vl);
    $display("nets %b %b", nh, nl);
  end
endmodule
