// 6.5, 10.6.2: an output port of a child assigns its variable continuously.
module child(output logic o);
  assign o = 1'b0;
endmodule

module top;
  logic [1:0] v;
  child u(.o(v[0]));
  initial begin
    v[1] = 1'b1;
    force v = 2'b01; // illegal
  end
endmodule
