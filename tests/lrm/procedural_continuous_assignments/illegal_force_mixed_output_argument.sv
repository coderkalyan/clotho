// 10.6.2, 13.5: the procedural assignment is the copy out of an output argument.
module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  task give(output logic o);
    o = 1'b1;
  endtask
  initial begin
    give(v[1]);
    force v = 2'b01; // illegal
  end
endmodule
